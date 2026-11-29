/* wclobby's rooms (include/wclobby.h) on lobbylink's C++ client: the
 * logical connections over its links, as dosbox3d's wclobby/src/lib.rs has
 * them over its Rust client.
 *
 * One thread reads the client's events into a board of slots, which the C
 * side reads under a mutex and a condition variable; a thread for each player
 * sends that player's reliable messages in order. */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "wclobby.h"

#include <lobbylink/lobbylink.hpp>

#include "log.h"
#include "roots.h"
#include "signaling.h"

namespace wcl {

namespace {

const size_t kMaxBestEffort = 16000;
const size_t kMaxReliable = 16 << 20;
const size_t kBestEffortKept = 64;
const size_t kPageKept = 256;
/* How long close() lets queued messages go out, and waits for the leave. */
const int kCloseTimeoutMs = 3000;

/* Reliable messages starting "WCL\x01" are the browser page's lobby; a
 * protobuf message never starts with 0x57 (wire type 7). */
bool IsLobbyMessage(const std::string &data)
{
    return data.size() >= 4 && data.compare(0, 4, "WCL\x01", 4) == 0;
}

/* A slot as the C side sees it. */
enum class LinkState { Down, Up, Flaky, Gone };

struct Slot {
    bool occupied = false;
    LinkState link = LinkState::Down;
    uint32_t gen = 0;
    /* The C side holds a stream for the current generation. */
    bool attached = false;
    std::deque<std::string> inbox;
    std::deque<std::string> beInbox;

    bool Live() const { return occupied && (link == LinkState::Up || link == LinkState::Flaky); }
    int StateCode() const
    {
        if (!occupied)
            return WCLOBBY_PEER_ABSENT;
        switch (link) {
        case LinkState::Down:
            return WCLOBBY_PEER_DOWN;
        case LinkState::Gone:
            return WCLOBBY_PEER_GONE;
        default:
            return WCLOBBY_PEER_UP;
        }
    }
    /* Nothing the C side holds for this slot is valid any more. */
    void NewGeneration()
    {
        gen++;
        attached = false;
        inbox.clear();
        beInbox.clear();
    }
};

struct Board {
    bool closed = false;
    /* The signalling WebSocket is up (new players can still join). */
    bool signaling = true;
    std::vector<Slot> slots;
    /* The browser page's lobby messages, with their senders. */
    std::deque<std::pair<uint16_t, std::string>> pageInbox;

    Slot *At(uint16_t id) { return id < slots.size() ? &slots[id] : nullptr; }

    void LinkUp(uint16_t id)
    {
        Slot *p = At(id);
        if (!p)
            return;
        if (p->link == LinkState::Flaky) {
            p->link = LinkState::Up;
            Log(LOG_INFO, "player " + std::to_string(id) + ": link recovered");
        } else if (p->link == LinkState::Down || p->link == LinkState::Gone) {
            p->link = LinkState::Up;
            p->NewGeneration();
            Log(LOG_INFO, "player " + std::to_string(id) + ": link up");
        }
    }
    void LinkGone(uint16_t id, const std::string &why)
    {
        Slot *p = At(id);
        if (!p || p->link == LinkState::Gone)
            return;
        bool wasLive = p->link == LinkState::Up || p->link == LinkState::Flaky;
        p->link = LinkState::Gone;
        p->NewGeneration();
        if (wasLive)
            Log(LOG_INFO, "player " + std::to_string(id) + ": link lost (" + why + ")");
    }
    /* A fresh peer connection is negotiating: a live link we still believe
     * in belonged to the one before. */
    void LinkForming(uint16_t id)
    {
        Slot *p = At(id);
        if (!p)
            return;
        if (p->link == LinkState::Up || p->link == LinkState::Flaky)
            LinkGone(id, "rebuilt");
        p->link = LinkState::Down;
    }
    void PlayerPresent(uint16_t id, const std::string &what)
    {
        LinkForming(id);
        if (Slot *p = At(id)) {
            p->occupied = true;
            Log(LOG_INFO, "player " + std::to_string(id) + " " + what);
        }
    }
    void PlayerAbsent(uint16_t id, const std::string &why)
    {
        LinkGone(id, why);
        if (Slot *p = At(id)) {
            p->occupied = false;
            Log(LOG_INFO, "player " + std::to_string(id) + " left (" + why + ")");
        }
    }
    void Deliver(uint16_t from, std::string data)
    {
        if (IsLobbyMessage(data)) {
            /* (Left in the game's inbox, a browser guest's hello would make
             * the host accept a peer whose game has not said a word.) */
            LinkUp(from);
            if (pageInbox.size() >= kPageKept)
                pageInbox.pop_front();
            pageInbox.emplace_back(from, std::move(data));
            return;
        }
        if (data.empty()) {
            /* The peer's hangup. */
            if (Slot *p = At(from)) {
                Log(p->attached ? LOG_INFO : LOG_EVENT,
                    "player " + std::to_string(from) + (p->attached ? " hung up" : " hung up before we accepted"));
                p->NewGeneration();
            }
            return;
        }
        /* Data flows only over an open channel: as good as "connected". */
        LinkUp(from);
        if (Slot *p = At(from))
            p->inbox.push_back(std::move(data));
    }
    void DeliverBestEffort(uint16_t from, std::string data)
    {
        if (data.empty())
            return;
        LinkUp(from);
        if (Slot *p = At(from)) {
            if (p->beInbox.size() >= kBestEffortKept)
                p->beInbox.pop_front();
            p->beInbox.push_back(std::move(data));
        }
    }
    void CloseAll()
    {
        closed = true;
        for (size_t id = 0; id < slots.size(); id++)
            LinkGone(uint16_t(id), "lobby closed");
    }
};

} // namespace

class Room {
public:
    static std::unique_ptr<Room> Join(const wclobby_options_t &opts, std::string &error);
    ~Room();

    /* The C side's view. */
    std::mutex mMutex;
    std::condition_variable mCv;
    Board mBoard;
    uint16_t mSelfId = 0;
    uint16_t mMaxPlayers = 0;

    template <typename F> void Update(F f)
    {
        {
            std::lock_guard<std::mutex> lock(mMutex);
            f(mBoard);
        }
        mCv.notify_all();
    }
    void QueueReliable(uint16_t to, std::string data);
    void SendBestEffort(uint16_t to, const std::string &data);
    void Close();

private:
    /* One player's reliable messages, sent in order by its own thread (a
     * send waits for the link and the channel's buffer). */
    struct Sender {
        std::deque<std::string> queue;
        bool busy = false;
        std::thread thread;
    };

    Room() = default;
    void ReadEvents();
    void Handle(const lobbylink::Event &ev);
    void SendLoop(uint16_t to);

    std::unique_ptr<lobbylink::P2PGame> mGame;
    std::thread mReader;
    std::mutex mSendMutex;
    std::condition_variable mSendCv;
    std::map<uint16_t, Sender> mSenders;
    bool mClosing = false;
    bool mClosed = false;
};

std::unique_ptr<Room> Room::Join(const wclobby_options_t &opts, std::string &error)
{
    RtcInit();
    if (!opts.server || !opts.code) {
        error = "invalid-options: server and code are required";
        return nullptr;
    }
    lobbylink::ConnectOptions connect(opts.server, opts.code);
    if (opts.create_max_players > 0)
        connect.create = lobbylink::CreateOptions(opts.create_max_players);
    connect.forceRelay = opts.force_relay != 0;
    if (opts.origin)
        connect.origin = std::string(opts.origin);
    if (opts.token_path)
        connect.tokenFile = opts.token_path;
    connect.caCertificates = RootCertificates();
    std::unique_ptr<Room> room(new Room());
    try {
        room->mGame = lobbylink::P2PGame::connect(connect);
    } catch (const lobbylink::LobbyError &e) {
        error = e.what();
        return nullptr;
    }
    room->mSelfId = uint16_t(room->mGame->selfId());
    room->mMaxPlayers = uint16_t(room->mGame->maxPlayers());
    room->Update([&](Board &b) {
        b.slots.assign(room->mMaxPlayers, Slot());
        for (const auto &p : room->mGame->players())
            if (p.occupied && p.id >= 0 && size_t(p.id) < b.slots.size())
                b.slots[size_t(p.id)].occupied = true;
    });
    Room *raw = room.get();
    room->mReader = std::thread([raw] { raw->ReadEvents(); });
    return room;
}

Room::~Room()
{
    Close();
}

void Room::ReadEvents()
{
    for (;;) {
        lobbylink::Event ev = mGame->nextEvent();
        if (ev.type == lobbylink::Event::Type::Closed)
            break;
        Handle(ev);
    }
}

void Room::Handle(const lobbylink::Event &ev)
{
    using Type = lobbylink::Event::Type;
    uint16_t id = uint16_t(ev.playerId < 0 ? 0 : ev.playerId);
    std::string who = "player " + std::to_string(ev.playerId);
    switch (ev.type) {
    case Type::Message: {
        std::string data(ev.data.begin(), ev.data.end());
        if (ev.kind == lobbylink::MessageKind::Reliable)
            Update([&](Board &b) { b.Deliver(id, std::move(data)); });
        else
            Update([&](Board &b) { b.DeliverBestEffort(id, std::move(data)); });
        break;
    }
    case Type::PlayerJoined:
        Update([&](Board &b) { b.PlayerPresent(id, "joined"); });
        break;
    case Type::PlayerRejoined:
        Update([&](Board &b) { b.PlayerPresent(id, "rejoined"); });
        break;
    case Type::PlayerReplaced:
        Update([&](Board &b) { b.PlayerPresent(id, "was replaced"); });
        break;
    case Type::PlayerLeft:
        if (ev.reason == "explicit-leave")
            Update([&](Board &b) { b.PlayerAbsent(id, "left the room"); });
        else
            /* Only its socket to the server: the lobby keeps the slot and the
             * WebRTC link is unaffected; a dead process shows as a failed link. */
            Log(LOG_INFO, who + " lost its lobby connection; game link unaffected");
        break;
    case Type::Started:
        Log(LOG_EVENT, "room started");
        break;
    case Type::PeerState:
        Log(LOG_EVENT, who + ": peer connection " + ev.state);
        Update([&](Board &b) {
            if (ev.state == "connected")
                b.LinkUp(id);
            else if (ev.state == "disconnected") {
                if (Slot *p = b.At(id))
                    if (p->link == LinkState::Up)
                        p->link = LinkState::Flaky;
            } else if (ev.state == "failed" || ev.state == "closed")
                b.LinkGone(id, ev.state);
            else
                b.LinkForming(id);
        });
        break;
    case Type::LobbyError:
        Log(LOG_ERROR, "lobby error " + ev.code + ": " + ev.message);
        break;
    case Type::SignalingClosed:
        if (ev.code == "replaced" || ev.code == "session-superseded" || ev.code == "room-expired") {
            Log(LOG_ERROR, "lobby session over (" + ev.code + ": " + ev.message + ")");
            Update([](Board &b) { b.CloseAll(); });
        } else {
            Log(LOG_ERROR, "lobby signaling lost (" + ev.code + ": " + ev.message +
                               "); existing links continue, nobody new can join");
            Update([](Board &b) { b.signaling = false; });
        }
        break;
    case Type::Closed:
        break;
    }
}

void Room::QueueReliable(uint16_t to, std::string data)
{
    std::lock_guard<std::mutex> lock(mSendMutex);
    if (mClosing)
        return;
    Sender &s = mSenders[to];
    s.queue.push_back(std::move(data));
    if (!s.thread.joinable())
        s.thread = std::thread([this, to] { SendLoop(to); });
    mSendCv.notify_all();
}

void Room::SendLoop(uint16_t to)
{
    std::unique_lock<std::mutex> lock(mSendMutex);
    for (;;) {
        Sender &s = mSenders[to];
        mSendCv.wait(lock, [&] { return !s.queue.empty() || mClosed; });
        if (s.queue.empty())
            return;
        std::string data = std::move(s.queue.front());
        s.queue.pop_front();
        s.busy = true;
        lock.unlock();
        try {
            mGame->sendReliable(to, reinterpret_cast<const uint8_t *>(data.data()), data.size());
        } catch (const lobbylink::LobbyError &e) {
            Log(LOG_ERROR, "send to player " + std::to_string(to) + " failed: " + e.what());
            Update([&](Board &b) { b.LinkGone(to, "send failed"); });
        }
        lock.lock();
        mSenders[to].busy = false;
        mSendCv.notify_all();
    }
}

void Room::SendBestEffort(uint16_t to, const std::string &data)
{
    /* (Dropped when the channel is not open or its buffer is full: the contract.) */
    try {
        mGame->sendBestEffort(to, reinterpret_cast<const uint8_t *>(data.data()), data.size());
    } catch (const lobbylink::LobbyError &) {
    }
}

/* Lets what is queued go out (for a while), then leaves the room. */
void Room::Close()
{
    {
        std::unique_lock<std::mutex> lock(mSendMutex);
        if (mClosing)
            return;
        mClosing = true;
        mSendCv.wait_for(lock, std::chrono::milliseconds(kCloseTimeoutMs), [this] {
            for (auto &entry : mSenders)
                if (!entry.second.queue.empty() || entry.second.busy)
                    return false;
            return true;
        });
    }
    if (mGame)
        mGame->close();
    {
        std::lock_guard<std::mutex> lock(mSendMutex);
        mClosed = true;
        for (auto &entry : mSenders)
            entry.second.queue.clear();
    }
    mSendCv.notify_all();
    for (auto &entry : mSenders)
        if (entry.second.thread.joinable())
            entry.second.thread.join();
    if (mReader.joinable())
        mReader.join();
    Update([](Board &b) {
        b.signaling = false;
        b.CloseAll();
    });
}

} // namespace wcl

/* -- the C API ------------------------------------------------------------- */

struct wclobby {
    std::unique_ptr<wcl::Room> room;
};

namespace {

void WriteError(char *err, size_t errLen, const std::string &message)
{
    if (!err || errLen == 0)
        return;
    size_t n = std::min(message.size(), errLen - 1);
    std::memcpy(err, message.data(), n);
    err[n] = '\0';
}

/* Runs check until it gives a value (>= 0 or -1) or the timeout passes (0);
 * timeout < 0 waits forever. */
template <typename F> int WaitUntil(wcl::Room &room, int32_t timeoutMs, F check)
{
    std::unique_lock<std::mutex> lock(room.mMutex);
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs < 0 ? 0 : timeoutMs);
    for (;;) {
        int r = check(room.mBoard);
        if (r != 0)
            return r;
        if (timeoutMs < 0)
            room.mCv.wait(lock);
        else if (room.mCv.wait_until(lock, deadline) == std::cv_status::timeout) {
            r = check(room.mBoard);
            return r;
        }
    }
}

void FillBuf(wclobby_buf_t *out, const std::string &data)
{
    out->len = data.size();
    out->data = static_cast<uint8_t *>(std::malloc(data.size() ? data.size() : 1));
    if (!data.empty())
        std::memcpy(out->data, data.data(), data.size());
}

} // namespace

extern "C" {

wclobby_t *wclobby_connect(const wclobby_options_t *opts, char *err, size_t err_len)
{
    if (!opts) {
        WriteError(err, err_len, "invalid-options: NULL options");
        return nullptr;
    }
    std::string code = opts->code ? opts->code : "";
    std::string server = opts->server ? opts->server : "";
    wcl::Log(wcl::LOG_INFO, "joining room " + code + " at " + server);
    std::string error;
    auto room = wcl::Room::Join(*opts, error);
    if (!room) {
        wcl::Log(wcl::LOG_ERROR, "joining room " + code + " failed: " + error);
        WriteError(err, err_len, error);
        return nullptr;
    }
    wcl::Log(wcl::LOG_INFO, "joined room " + code + " as player " + std::to_string(room->mSelfId) + " of " +
                                std::to_string(room->mMaxPlayers));
    return new wclobby{std::move(room)};
}

void wclobby_close(wclobby_t *h)
{
    if (!h)
        return;
    h->room->Close();
    delete h;
}

uint16_t wclobby_self_id(const wclobby_t *h)
{
    return h->room->mSelfId;
}

uint16_t wclobby_max_players(const wclobby_t *h)
{
    return h->room->mMaxPlayers;
}

int wclobby_signaling_alive(const wclobby_t *h)
{
    std::lock_guard<std::mutex> lock(h->room->mMutex);
    return h->room->mBoard.signaling && !h->room->mBoard.closed;
}

int wclobby_peer_state(const wclobby_t *h, uint16_t player, uint32_t *gen_out)
{
    std::lock_guard<std::mutex> lock(h->room->mMutex);
    auto *p = h->room->mBoard.At(player);
    if (!p)
        return WCLOBBY_PEER_ABSENT;
    if (gen_out)
        *gen_out = p->gen;
    return p->StateCode();
}

int wclobby_open(wclobby_t *h, uint16_t player, int32_t timeout_ms, uint32_t *gen_out)
{
    uint32_t gen = 0;
    int r = WaitUntil(*h->room, timeout_ms, [&](wcl::Board &b) {
        if (b.closed)
            return -1;
        auto *p = b.At(player);
        if (!p)
            return 0;
        if (!p->occupied)
            return -1;
        if (p->Live()) {
            p->attached = true;
            gen = p->gen;
            return 1;
        }
        return 0;
    });
    if (r == 1 && gen_out)
        *gen_out = gen;
    return r;
}

int wclobby_accept(wclobby_t *h, int32_t timeout_ms, uint16_t *player_out, uint32_t *gen_out)
{
    uint16_t player = 0;
    uint32_t gen = 0;
    int r = WaitUntil(*h->room, timeout_ms, [&](wcl::Board &b) {
        if (b.closed)
            return -1;
        for (size_t id = 0; id < b.slots.size(); id++) {
            auto &p = b.slots[id];
            if (p.Live() && !p.attached && !p.inbox.empty()) {
                p.attached = true;
                player = uint16_t(id);
                gen = p.gen;
                return 1;
            }
        }
        return 0;
    });
    if (r == 1) {
        if (player_out)
            *player_out = player;
        if (gen_out)
            *gen_out = gen;
    }
    return r;
}

int wclobby_is_open(const wclobby_t *h, uint16_t player, uint32_t gen)
{
    std::lock_guard<std::mutex> lock(h->room->mMutex);
    auto &b = h->room->mBoard;
    if (b.closed)
        return 0;
    auto *p = b.At(player);
    return p && p->gen == gen && p->Live() && p->attached;
}

static int Sendable(wcl::Room &room, uint16_t to, uint32_t gen)
{
    std::lock_guard<std::mutex> lock(room.mMutex);
    if (room.mBoard.closed)
        return 0;
    auto *p = room.mBoard.At(to);
    return p && p->gen == gen && p->Live();
}

int wclobby_send(wclobby_t *h, uint16_t to, uint32_t gen, const uint8_t *data, size_t len)
{
    /* (Empty is the hangup marker; the game never sends it.) */
    if (len == 0 || len > wcl::kMaxReliable || !Sendable(*h->room, to, gen))
        return -1;
    h->room->QueueReliable(to, std::string(reinterpret_cast<const char *>(data), len));
    return 0;
}

int wclobby_recv(wclobby_t *h, uint16_t from, uint32_t gen, int32_t timeout_ms, wclobby_buf_t *out)
{
    std::string data;
    int r = WaitUntil(*h->room, timeout_ms, [&](wcl::Board &b) {
        if (b.closed)
            return -1;
        auto *p = b.At(from);
        if (!p)
            return 0;
        if (p->gen != gen)
            return -1;
        if (!p->inbox.empty()) {
            data = std::move(p->inbox.front());
            p->inbox.pop_front();
            return 1;
        }
        return p->Live() ? 0 : -1;
    });
    if (r == 1)
        FillBuf(out, data);
    return r;
}

int wclobby_recv_page(wclobby_t *h, int32_t timeout_ms, uint16_t *from_out, wclobby_buf_t *out)
{
    std::pair<uint16_t, std::string> message;
    int r = WaitUntil(*h->room, timeout_ms, [&](wcl::Board &b) {
        if (!b.pageInbox.empty()) {
            message = std::move(b.pageInbox.front());
            b.pageInbox.pop_front();
            return 1;
        }
        return b.closed ? -1 : 0;
    });
    if (r == 1) {
        *from_out = message.first;
        FillBuf(out, message.second);
    }
    return r;
}

int wclobby_send_best_effort(wclobby_t *h, uint16_t to, uint32_t gen, const uint8_t *data, size_t len)
{
    if (len == 0 || !Sendable(*h->room, to, gen))
        return -1;
    if (len > wcl::kMaxBestEffort)
        return -1;
    h->room->SendBestEffort(to, std::string(reinterpret_cast<const char *>(data), len));
    return 0;
}

int wclobby_recv_best_effort(wclobby_t *h, uint16_t from, uint32_t gen, wclobby_buf_t *out)
{
    std::string data;
    {
        std::lock_guard<std::mutex> lock(h->room->mMutex);
        auto &b = h->room->mBoard;
        if (b.closed)
            return -1;
        auto *p = b.At(from);
        if (!p || p->gen != gen)
            return -1;
        if (p->beInbox.empty())
            return p->Live() ? 0 : -1;
        data = std::move(p->beInbox.front());
        p->beInbox.pop_front();
    }
    FillBuf(out, data);
    return 1;
}

void wclobby_buf_free(wclobby_buf_t *buf)
{
    if (!buf || !buf->data)
        return;
    std::free(buf->data);
    buf->data = nullptr;
    buf->len = 0;
}

void wclobby_hangup(wclobby_t *h, uint16_t player, uint32_t gen)
{
    bool tellPeer = false;
    {
        std::lock_guard<std::mutex> lock(h->room->mMutex);
        auto *p = h->room->mBoard.At(player);
        if (p && p->gen == gen && p->attached) {
            tellPeer = p->Live();
            p->NewGeneration();
            wcl::Log(wcl::LOG_INFO, "hanging up on player " + std::to_string(player));
        }
    }
    h->room->mCv.notify_all();
    if (tellPeer)
        h->room->QueueReliable(player, std::string());
}

} // extern "C"
