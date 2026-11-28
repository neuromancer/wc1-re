/* The streams a session talks over: TCP, framed as dosbox3d frames it (a
 * three-byte big-endian length whose top bit marks a best-effort message),
 * and lobbylink rooms through wclobby. Each stream sorts what arrives into
 * a game queue, a chat queue and the best-effort positions. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200112L
#endif
#include "net/net_internal.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL.h>
#include <pb_decode.h>
#include <pb_encode.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET NetSocket;
#define NET_BAD_SOCKET INVALID_SOCKET
#define NetCloseSocket closesocket
#define NET_WOULD_BLOCK(err) ((err) == WSAEWOULDBLOCK)
static int NetSocketError(void)
{
    return WSAGetLastError();
}
#else
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int NetSocket;
#define NET_BAD_SOCKET (-1)
#define NetCloseSocket close
#define NET_WOULD_BLOCK(err) ((err) == EAGAIN || (err) == EWOULDBLOCK || (err) == EINPROGRESS)
static int NetSocketError(void)
{
    return errno;
}
#endif

#ifdef SDL_NET_LOBBY
#include "wclobby.h"
#endif

#define NET_MAX_MESSAGE ((1 << 23) - 1)
#define NET_QUEUE_LIMIT 1024
#define NET_BEST_EFFORT_KEPT 64

typedef struct NetQueue {
    wcnet_NetworkMessage *items[NET_QUEUE_LIMIT];
    int head;
    int count;
} NetQueue;

struct NetStream {
    int lobby;
    int dead;
    int seat;
    NetSocket sock;
    unsigned char *rx;
    size_t rxSize;
    size_t rxCap;
#ifdef SDL_NET_LOBBY
    wclobby_t *room;
    uint16_t player;
    uint32_t gen;
#endif
    NetQueue queues[2];
    NetQueue bestEffort;
};

struct NetListener {
    int lobby;
    NetSocket sock;
    int seats;
#ifdef SDL_NET_LOBBY
    wclobby_t *room;
#endif
};

static int nNetLogLevel = -1;

void SdlNetLog(int level, const char *format, ...)
{
    va_list args;

    if (nNetLogLevel < 0) {
        const char *env = getenv("WCNET_LOG");
        nNetLogLevel = env != NULL && *env != '\0' ? atoi(env) : 1;
    }
    if (level > nNetLogLevel)
        return;
    fprintf(stderr, "wcnet: ");
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

double SdlNetNowMs(void)
{
    return (double)SDL_GetPerformanceCounter() * 1000.0 /
           (double)SDL_GetPerformanceFrequency();
}

static void NetStartSockets(void)
{
#ifdef _WIN32
    static int started;
    WSADATA data;

    if (!started && WSAStartup(MAKEWORD(2, 2), &data) == 0)
        started = 1;
#endif
}

static void NetSetNonBlocking(NetSocket sock)
{
#ifdef _WIN32
    u_long on = 1;

    ioctlsocket(sock, FIONBIO, &on);
#else
    fcntl(sock, F_SETFL, fcntl(sock, F_GETFL, 0) | O_NONBLOCK);
#endif
}

static void NetSetNoDelay(NetSocket sock)
{
    int on = 1;

    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (const char *)&on, sizeof(on));
}

void SdlNetFreeMessage(wcnet_NetworkMessage *msg)
{
    pb_release(wcnet_NetworkMessage_fields, msg);
    memset(msg, 0, sizeof(*msg));
}

static void NetQueuePush(NetQueue *queue, wcnet_NetworkMessage *msg, int keep)
{
    if (queue->count >= keep) {
        wcnet_NetworkMessage *old = queue->items[queue->head];

        SdlNetFreeMessage(old);
        free(old);
        queue->head = (queue->head + 1) % NET_QUEUE_LIMIT;
        queue->count--;
    }
    queue->items[(queue->head + queue->count) % NET_QUEUE_LIMIT] = msg;
    queue->count++;
}

static wcnet_NetworkMessage *NetQueuePop(NetQueue *queue)
{
    wcnet_NetworkMessage *msg;

    if (queue->count == 0)
        return NULL;
    msg = queue->items[queue->head];
    queue->head = (queue->head + 1) % NET_QUEUE_LIMIT;
    queue->count--;
    return msg;
}

static void NetQueueClear(NetQueue *queue)
{
    wcnet_NetworkMessage *msg;

    while ((msg = NetQueuePop(queue)) != NULL) {
        SdlNetFreeMessage(msg);
        free(msg);
    }
}

/* dosbox3d routes chat, and what WC1 does not know (other games' presence
 * and scenes), away from the game's own messages. */
static int NetCategory(const wcnet_NetworkMessage *msg)
{
    if (msg->has_chat)
        return NET_CAT_CHAT;
    if (!msg->has_connect && !msg->has_game && !msg->has_frame &&
        !msg->has_start_mission_req && !msg->has_start_briefing_req &&
        !msg->has_briefing_start)
        return NET_CAT_CHAT;
    return NET_CAT_GAME;
}

/* The page of a browser peer sends its own JSON after "WCL\1". */
static int NetIsPageMessage(const unsigned char *data, size_t size)
{
    return size >= 4 && data[0] == 0x57 && data[1] == 0x43 &&
           data[2] == 0x4C && data[3] == 0x01;
}

static void NetDeliver(NetStream *stream, const unsigned char *data, size_t size,
                       int bestEffort)
{
    wcnet_NetworkMessage *msg;
    pb_istream_t in;

    if (size == 0 || NetIsPageMessage(data, size))
        return;
    msg = (wcnet_NetworkMessage *)calloc(1, sizeof(*msg));
    if (msg == NULL)
        return;
    in = pb_istream_from_buffer(data, size);
    if (!pb_decode(&in, wcnet_NetworkMessage_fields, msg)) {
        SdlNetFreeMessage(msg);
        free(msg);
        if (!bestEffort) {
            SdlNetLog(0, "a message that does not parse (%s): closing the link",
                      PB_GET_ERROR(&in));
            stream->dead = 1;
        }
        return;
    }
    if (bestEffort)
        NetQueuePush(&stream->bestEffort, msg, NET_BEST_EFFORT_KEPT);
    else
        NetQueuePush(&stream->queues[NetCategory(msg)], msg, NET_QUEUE_LIMIT);
}

static void NetPumpTcp(NetStream *stream)
{
    for (;;) {
        int got;

        if (stream->rxCap - stream->rxSize < 65536) {
            size_t cap = stream->rxCap ? stream->rxCap * 2 : 131072;
            unsigned char *rx = (unsigned char *)realloc(stream->rx, cap);

            if (rx == NULL) {
                stream->dead = 1;
                return;
            }
            stream->rx = rx;
            stream->rxCap = cap;
        }
        got = recv(stream->sock, (char *)stream->rx + stream->rxSize,
                   (int)(stream->rxCap - stream->rxSize), 0);
        if (got == 0) {
            stream->dead = 1;
            break;
        }
        if (got < 0) {
            if (!NET_WOULD_BLOCK(NetSocketError()))
                stream->dead = 1;
            break;
        }
        stream->rxSize += (size_t)got;
    }
    for (;;) {
        size_t length;
        int bestEffort;

        if (stream->rxSize < 3)
            break;
        bestEffort = (stream->rx[0] & 0x80) != 0;
        length = ((size_t)(stream->rx[0] & 0x7f) << 16) |
                 ((size_t)stream->rx[1] << 8) | stream->rx[2];
        if (length == 0) {
            stream->dead = 1;
            stream->rxSize = 0;
            break;
        }
        if (stream->rxSize < 3 + length)
            break;
        NetDeliver(stream, stream->rx + 3, length, bestEffort);
        memmove(stream->rx, stream->rx + 3 + length, stream->rxSize - 3 - length);
        stream->rxSize -= 3 + length;
    }
}

#ifdef SDL_NET_LOBBY
static void NetPumpLobby(NetStream *stream)
{
    wclobby_buf_t buf;
    int got;

    for (;;) {
        got = wclobby_recv(stream->room, stream->player, stream->gen, 0, &buf);
        if (got < 0) {
            stream->dead = 1;
            break;
        }
        if (got == 0)
            break;
        NetDeliver(stream, buf.data, buf.len, 0);
        wclobby_buf_free(&buf);
    }
    for (;;) {
        got = wclobby_recv_best_effort(stream->room, stream->player, stream->gen, &buf);
        if (got <= 0)
            break;
        NetDeliver(stream, buf.data, buf.len, 1);
        wclobby_buf_free(&buf);
    }
}
#endif

static void NetPump(NetStream *stream)
{
    if (stream == NULL || stream->dead)
        return;
#ifdef SDL_NET_LOBBY
    if (stream->lobby) {
        NetPumpLobby(stream);
        return;
    }
#endif
    NetPumpTcp(stream);
}

static int NetSendAll(NetSocket sock, const unsigned char *data, size_t size)
{
    double deadline = SdlNetNowMs() + 5000.0;

    while (size > 0) {
        int sent = send(sock, (const char *)data, (int)size, 0);

        if (sent > 0) {
            data += sent;
            size -= (size_t)sent;
            continue;
        }
        if (sent < 0 && NET_WOULD_BLOCK(NetSocketError())) {
            fd_set writable;
            struct timeval wait;

            if (SdlNetNowMs() > deadline)
                return -1;
            FD_ZERO(&writable);
            FD_SET(sock, &writable);
            wait.tv_sec = 0;
            wait.tv_usec = 20000;
            select((int)sock + 1, NULL, &writable, NULL, &wait);
            continue;
        }
        return -1;
    }
    return 0;
}

static int NetSendMessage(NetStream *stream, const wcnet_NetworkMessage *msg,
                          int bestEffort)
{
    size_t size;
    unsigned char *data;
    pb_ostream_t out;
    int result = -1;

    if (stream == NULL || stream->dead)
        return -1;
    if (!pb_get_encoded_size(&size, wcnet_NetworkMessage_fields, msg) ||
        size == 0 || size > NET_MAX_MESSAGE)
        return bestEffort ? 0 : -1;
    data = (unsigned char *)malloc(size + 3);
    if (data == NULL)
        return -1;
    out = pb_ostream_from_buffer(data + 3, size);
    if (!pb_encode(&out, wcnet_NetworkMessage_fields, msg)) {
        SdlNetLog(0, "cannot encode a message: %s", PB_GET_ERROR(&out));
        free(data);
        return -1;
    }
#ifdef SDL_NET_LOBBY
    if (stream->lobby) {
        if (bestEffort)
            result = wclobby_send_best_effort(stream->room, stream->player,
                                              stream->gen, data + 3, size) < 0 ? -1 : 0;
        else
            result = wclobby_send(stream->room, stream->player, stream->gen,
                                  data + 3, size) < 0 ? -1 : 0;
        free(data);
        if (result < 0 && !bestEffort)
            stream->dead = 1;
        return result;
    }
#endif
    data[0] = (unsigned char)(((size >> 16) & 0x7f) | (bestEffort ? 0x80 : 0));
    data[1] = (unsigned char)(size >> 8);
    data[2] = (unsigned char)size;
    result = NetSendAll(stream->sock, data, size + 3);
    free(data);
    if (result < 0)
        stream->dead = 1;
    return result;
}

int SdlNetSend(NetStream *stream, const wcnet_NetworkMessage *msg)
{
    return NetSendMessage(stream, msg, 0);
}

int SdlNetSendBestEffort(NetStream *stream, const wcnet_NetworkMessage *msg)
{
    NetSendMessage(stream, msg, 1);
    return 0;
}

/* 1 with a message (free it with SdlNetFreeMessage), 0 with none, -1 when the
 * link has gone and nothing of that kind is left. */
int SdlNetPoll(NetStream *stream, int category, wcnet_NetworkMessage *msg)
{
    wcnet_NetworkMessage *got;

    if (stream == NULL)
        return -1;
    NetPump(stream);
    got = NetQueuePop(&stream->queues[category]);
    if (got == NULL)
        return stream->dead ? -1 : 0;
    *msg = *got;
    free(got);
    return 1;
}

int SdlNetPollBestEffort(NetStream *stream, wcnet_NetworkMessage *msg)
{
    wcnet_NetworkMessage *got;

    if (stream == NULL)
        return -1;
    NetPump(stream);
    got = NetQueuePop(&stream->bestEffort);
    if (got == NULL)
        return stream->dead ? -1 : 0;
    *msg = *got;
    free(got);
    return 1;
}

/* Sleeps until something arrives on the stream, or for ms at most. */
void SdlNetWait(NetStream *stream, int ms)
{
    if (stream != NULL && !stream->lobby && !stream->dead) {
        fd_set readable;
        struct timeval wait;

        FD_ZERO(&readable);
        FD_SET(stream->sock, &readable);
        wait.tv_sec = ms / 1000;
        wait.tv_usec = (ms % 1000) * 1000;
        select((int)stream->sock + 1, &readable, NULL, NULL, &wait);
        return;
    }
    SDL_Delay((Uint32)(ms > 0 ? ms : 1));
}

int SdlNetStreamOpen(const NetStream *stream)
{
    return stream != NULL && !stream->dead;
}

int SdlNetStreamSeat(const NetStream *stream)
{
    return stream != NULL ? stream->seat : -1;
}

static NetStream *NetNewStream(void)
{
    NetStream *stream = (NetStream *)calloc(1, sizeof(NetStream));

    if (stream != NULL) {
        stream->sock = NET_BAD_SOCKET;
        stream->seat = -1;
    }
    return stream;
}

void SdlNetCloseStream(NetStream *stream)
{
    int i;

    if (stream == NULL)
        return;
#ifdef SDL_NET_LOBBY
    if (stream->lobby)
        wclobby_hangup(stream->room, stream->player, stream->gen);
#endif
    if (stream->sock != NET_BAD_SOCKET)
        NetCloseSocket(stream->sock);
    for (i = 0; i < 2; i++)
        NetQueueClear(&stream->queues[i]);
    NetQueueClear(&stream->bestEffort);
    free(stream->rx);
    free(stream);
}

NetListener *SdlNetListenTcp(const char *port)
{
    struct addrinfo hints;
    struct addrinfo *found;
    struct addrinfo *ai;
    NetListener *listener;
    NetSocket sock = NET_BAD_SOCKET;
    int on = 1;
    const char *seats = getenv("WCPLAYERS");

    NetStartSockets();
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    if (getaddrinfo(NULL, port, &hints, &found) != 0)
        return NULL;
    for (ai = found; ai != NULL; ai = ai->ai_next) {
        sock = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock == NET_BAD_SOCKET)
            continue;
        setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&on, sizeof(on));
        if (bind(sock, ai->ai_addr, (int)ai->ai_addrlen) == 0 && listen(sock, 5) == 0)
            break;
        NetCloseSocket(sock);
        sock = NET_BAD_SOCKET;
    }
    freeaddrinfo(found);
    if (sock == NET_BAD_SOCKET) {
        SdlNetLog(0, "cannot listen on port %s", port);
        return NULL;
    }
    NetSetNonBlocking(sock);
    listener = (NetListener *)calloc(1, sizeof(NetListener));
    if (listener == NULL) {
        NetCloseSocket(sock);
        return NULL;
    }
    listener->sock = sock;
    listener->seats = seats != NULL && atoi(seats) >= 2 ? atoi(seats) : 2;
    SdlNetLog(1, "listening on port %s", port);
    return listener;
}

NetStream *SdlNetAccept(NetListener *listener)
{
    NetStream *stream;

    if (listener == NULL)
        return NULL;
#ifdef SDL_NET_LOBBY
    if (listener->lobby) {
        uint16_t player;
        uint32_t gen;

        if (wclobby_accept(listener->room, 0, &player, &gen) != 1)
            return NULL;
        stream = NetNewStream();
        if (stream == NULL)
            return NULL;
        stream->lobby = 1;
        stream->room = listener->room;
        stream->player = player;
        stream->gen = gen;
        stream->seat = player;
        return stream;
    }
#endif
    {
        NetSocket sock = accept(listener->sock, NULL, NULL);

        if (sock == NET_BAD_SOCKET)
            return NULL;
        NetSetNonBlocking(sock);
        NetSetNoDelay(sock);
        stream = NetNewStream();
        if (stream == NULL) {
            NetCloseSocket(sock);
            return NULL;
        }
        stream->sock = sock;
        return stream;
    }
}

int SdlNetListenerSeats(NetListener *listener)
{
    if (listener == NULL)
        return 2;
#ifdef SDL_NET_LOBBY
    if (listener->lobby)
        return wclobby_max_players(listener->room);
#endif
    return listener->seats;
}

void SdlNetCloseListener(NetListener *listener)
{
    if (listener == NULL)
        return;
#ifdef SDL_NET_LOBBY
    if (listener->lobby) {
        wclobby_close(listener->room);
        free(listener);
        return;
    }
#endif
    if (listener->sock != NET_BAD_SOCKET)
        NetCloseSocket(listener->sock);
    free(listener);
}

NetStream *SdlNetConnectTcp(const char *host, const char *port)
{
    struct addrinfo hints;
    struct addrinfo *found;
    struct addrinfo *ai;
    NetSocket sock = NET_BAD_SOCKET;
    NetStream *stream;

    NetStartSockets();
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, port, &hints, &found) != 0) {
        SdlNetLog(0, "cannot resolve %s", host);
        return NULL;
    }
    for (ai = found; ai != NULL; ai = ai->ai_next) {
        sock = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock == NET_BAD_SOCKET)
            continue;
        if (connect(sock, ai->ai_addr, (int)ai->ai_addrlen) == 0)
            break;
        NetCloseSocket(sock);
        sock = NET_BAD_SOCKET;
    }
    freeaddrinfo(found);
    if (sock == NET_BAD_SOCKET)
        return NULL;
    NetSetNonBlocking(sock);
    NetSetNoDelay(sock);
    stream = NetNewStream();
    if (stream == NULL) {
        NetCloseSocket(sock);
        return NULL;
    }
    stream->sock = sock;
    return stream;
}

#ifdef SDL_NET_LOBBY
static void NetLobbyLog(int level, const char *msg)
{
    SdlNetLog(level + 1, "lobby: %s", msg);
}
#endif

/* Joins the room with that code: the first in it hosts. The handle is a
 * listener for the host and the way to the host for the others. */
NetListener *SdlNetJoinRoom(const char *room, int *isHost)
{
#ifdef SDL_NET_LOBBY
    wclobby_options_t options;
    NetListener *listener;
    wclobby_t *handle;
    char error[256];
    const char *server = getenv("WCLOBBY");
    const char *origin = getenv("WCLOBBY_ORIGIN");
    const char *relay = getenv("WCLOBBY_RELAY");
    const char *seats = getenv("WCPLAYERS");

    memset(&options, 0, sizeof(options));
    options.server = server != NULL && *server != '\0' ? server
                                                       : "https://pqrstuvw.xyz/lobbylink";
    options.code = room;
    options.origin = origin;
    options.create_max_players = (uint16_t)(seats != NULL && atoi(seats) >= 2 ? atoi(seats) : 2);
    options.force_relay = relay != NULL && *relay != '\0' && *relay != '0';
    wclobby_set_logger(NetLobbyLog);
    error[0] = '\0';
    handle = wclobby_connect(&options, error, sizeof(error));
    if (handle == NULL) {
        SdlNetLog(0, "cannot join room %s: %s", room, error);
        return NULL;
    }
    listener = (NetListener *)calloc(1, sizeof(NetListener));
    if (listener == NULL) {
        wclobby_close(handle);
        return NULL;
    }
    listener->lobby = 1;
    listener->sock = NET_BAD_SOCKET;
    listener->room = handle;
    *isHost = wclobby_self_id(handle) == 0;
    SdlNetLog(1, "in room %s as player %u of %u", room, wclobby_self_id(handle),
              wclobby_max_players(handle));
    return listener;
#else
    (void)isHost;
    SdlNetLog(0, "room %s: this build has no lobbylink rooms", room);
    return NULL;
#endif
}

/* A guest's link to the room's host (player 0). */
NetStream *SdlNetOpenRoomHost(NetListener *room, int timeoutMs)
{
#ifdef SDL_NET_LOBBY
    NetStream *stream;
    uint32_t gen;

    if (room == NULL || !room->lobby)
        return NULL;
    if (wclobby_peer_state(room->room, 0, &gen) == WCLOBBY_PEER_ABSENT) {
        SdlNetLog(1, "nobody holds the host's seat");
        return NULL;
    }
    if (wclobby_open(room->room, 0, timeoutMs, &gen) != 1)
        return NULL;
    stream = NetNewStream();
    if (stream == NULL)
        return NULL;
    stream->lobby = 1;
    stream->room = room->room;
    stream->player = 0;
    stream->gen = gen;
    stream->seat = wclobby_self_id(room->room);
    return stream;
#else
    (void)room;
    (void)timeoutMs;
    return NULL;
#endif
}
