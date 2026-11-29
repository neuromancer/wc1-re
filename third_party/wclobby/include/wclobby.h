/*
 *  wclobby: C ABI over the lobbylink Rust client (lobbylink/clients/rust)
 *  for DOSBox's Wing Commander multiplayer transport.
 *
 *  Model
 *  -----
 *  Joining a room gives every player a slot id 0..max_players-1 and a
 *  WebRTC reliable DataChannel to every other player.  On top of each
 *  physical link this layer keeps one *logical connection* at a time,
 *  identified by a generation number:
 *
 *    - the generation changes whenever the link comes up, dies, or either
 *      side hangs up (wclobby_hangup / a received hangup);
 *    - a caller holds a generation and passes it to send/recv; a mismatch
 *      means "your connection is gone", like EOF on a socket;
 *    - a peer becomes acceptable (wclobby_accept) when its first message
 *      arrives on a generation nobody has attached to yet, so hosts see
 *      "incoming connections" the way a TCP listener does, and a client
 *      can reconnect over the same link after a hangup.
 *
 *  Reliable messages starting with "WCL\x01" (the browser page's lobby) never
 *  reach a player's inbox: wclobby_recv_page reads them, from every player.
 *
 *  Everything blocks on a background thread that owns the WebRTC stack;
 *  timeouts are in milliseconds, <0 = wait forever, 0 = poll.
 */
#ifndef WCLOBBY_H_
#define WCLOBBY_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct wclobby wclobby_t;

typedef struct wclobby_options {
    const char *server;          /* "https://host[:port][/path]" of the lobby server; required */
    const char *code;            /* room code, 4-64 chars of [A-Za-z0-9_-]; required */
    const char *origin;          /* Origin header; NULL = derive from server, "" = send none */
    uint16_t create_max_players; /* >0: create the room with this many slots if it does not exist */
    int force_relay;             /* non-zero: TURN relay only (for testing) */
    const char *token_path;      /* file for resume-token persistence; NULL = none */
    int no_keepalive;            /* non-zero: no periodic WebSocket ping on the signaling
                                    connection (for testing what idle proxies do) */
} wclobby_options_t;

/* Levels follow wcnet_log.h: 0 errors, 1 lifecycle, 2 per-event, 3 chatter.
 * Without a logger, messages go to stderr. */
typedef void (*wclobby_log_fn)(int level, const char *msg);
void wclobby_set_logger(wclobby_log_fn fn);

/* Joins (or creates) the room.  Blocks until joined or failed.  Returns NULL
 * on failure and, if err is non-NULL, writes "<code>: <message>" into it. */
wclobby_t *wclobby_connect(const wclobby_options_t *opts, char *err, size_t err_len);
/* Leaves the room and frees the handle.  Pending sends are flushed first. */
void wclobby_close(wclobby_t *h);

uint16_t wclobby_self_id(const wclobby_t *h);
uint16_t wclobby_max_players(const wclobby_t *h);
/* 1 while the signaling connection to the lobby server is up.  Losing it
 * does not affect established peer links, but nobody new can join. */
int wclobby_signaling_alive(const wclobby_t *h);

enum {
    WCLOBBY_PEER_ABSENT = 0, /* slot unoccupied */
    WCLOBBY_PEER_DOWN = 1,   /* occupied; data channel not (yet) open */
    WCLOBBY_PEER_UP = 2,     /* data channel open */
    WCLOBBY_PEER_GONE = 3    /* link failed or closed; a rebuilt link shows up as DOWN then UP */
};
/* Physical link state of a slot.  gen_out (optional) receives the current generation. */
int wclobby_peer_state(const wclobby_t *h, uint16_t player, uint32_t *gen_out);

/* Client side: waits until the link to `player` is up, attaches to it and
 * returns its generation.  1 = attached, 0 = timeout, -1 = closed, or the
 * slot is unoccupied. */
int wclobby_open(wclobby_t *h, uint16_t player, int32_t timeout_ms, uint32_t *gen_out);

/* Host side: waits for a peer with unread data on a generation nobody has
 * attached to, attaches to it and reports it.  1 = accepted, 0 = none
 * within the timeout, -1 = closed. */
int wclobby_accept(wclobby_t *h, int32_t timeout_ms, uint16_t *player_out, uint32_t *gen_out);

/* 1 while `gen` is the live logical connection to `player`, else 0. */
int wclobby_is_open(const wclobby_t *h, uint16_t player, uint32_t gen);

/* Queues one reliable, ordered message (up to 16 MiB) for the net thread.
 * 0 = queued, -1 = the connection is gone.  Delivery failures surface as a
 * generation change. */
int wclobby_send(wclobby_t *h, uint16_t to, uint32_t gen, const uint8_t *data, size_t len);

typedef struct wclobby_buf {
    uint8_t *data;
    size_t len;
} wclobby_buf_t;
/* Next message from `from` on connection `gen`.  1 = *out filled (release
 * with wclobby_buf_free), 0 = nothing within the timeout, -1 = the
 * connection is gone. */
int wclobby_recv(wclobby_t *h, uint16_t from, uint32_t gen, int32_t timeout_ms, wclobby_buf_t *out);
void wclobby_buf_free(wclobby_buf_t *buf);

/* The best-effort channel: one datagram (up to 16000 bytes) that may be
 * lost, or overtake another, and never holds the reliable messages back;
 * for what the next one supersedes (positions).  0 = handed to the net
 * thread (which drops it if the channel is not open or its buffer is
 * full), -1 = the connection is gone. */
int wclobby_send_best_effort(wclobby_t *h, uint16_t to, uint32_t gen, const uint8_t *data, size_t len);
/* Next best-effort message from `from` on connection `gen`, never waiting:
 * 1 = *out filled (release with wclobby_buf_free), 0 = none, -1 = the
 * connection is gone.  At most 64 are kept; older ones are dropped. */
int wclobby_recv_best_effort(wclobby_t *h, uint16_t from, uint32_t gen, wclobby_buf_t *out);

/* Ends the logical connection `gen` to `player`: tells the peer (its
 * recv/send start failing) and bumps the generation locally.  The physical
 * link stays up for a later wclobby_open/wclobby_accept. */
void wclobby_hangup(wclobby_t *h, uint16_t player, uint32_t gen);

/* The browser page's lobby messages ("WCL\x01" and JSON: its hello, chat and
 * start), from any player, the newest 256 kept: 1 with one (*from_out its
 * sender; free *out with wclobby_buf_free), 0 at the timeout, -1 once closed.
 * A native lobby sends its own with wclobby_send. */
int wclobby_recv_page(wclobby_t *h, int32_t timeout_ms, uint16_t *from_out, wclobby_buf_t *out);

/*
 *  The browser page's public lobby (web/hall.js), where pilots who do not
 *  know each other meet: a seat in the first of WC-LOBBY, WC-LOBBY0, ... with
 *  one free, a link to every pilot there, and the page's rules for chat
 *  (lines of at most 60 characters, no links, no profanity; two lines, then
 *  one a second, one every ten seconds from eight pilots up).  It has its own
 *  thread; only wclobby_hall_enter waits.
 *
 *  A room code said in a line is a link on the pages when it is a game's
 *  prefix, a hyphen and [A-Za-z0-9_-] (WC1-4821; the prefixes are
 *  web/chatfilter.js's GAME_TAGS, and "WC").  The page's own offer reads
 *  "WC1-4821 Gimle 2, 1 seat free".
 */
typedef struct wclobby_hall wclobby_hall_t;

/* Takes a seat in the lobby `hall_code` (NULL: the public row, WC-LOBBY) as
 * `name` (the pages show "Pilot N" for one that breaks the rules) with the
 * game's tag ("WC1").  `origin` as in wclobby_options_t.  Blocks until in;
 * NULL on failure, with "<code>: <message>" in err. */
wclobby_hall_t *wclobby_hall_enter(const char *server, const char *origin, const char *hall_code,
                                   const char *name, const char *game_tag, char *err, size_t err_len);
/* Gives the seat back and frees the handle. */
void wclobby_hall_leave(wclobby_hall_t *h);

/* The room this pilot sits in, given to a pilot who looks for an open game
 * while it has a free seat: its code, the page's id of the game ("wc1": a
 * page joins only a game it has files for) and its free seats.  NULL code:
 * none (or a private one). */
void wclobby_hall_set_room(wclobby_hall_t *h, const char *code, const char *game, int free_seats);

enum {
    WCLOBBY_HALL_SENT = 0,
    WCLOBBY_HALL_OUT = -1,   /* not in the lobby */
    WCLOBBY_HALL_WAIT = -2,  /* too soon after the last lines: try again later */
    WCLOBBY_HALL_RULES = -3  /* empty, too long, a link or profanity */
};
/* Says a line in the lobby. */
int wclobby_hall_say(wclobby_hall_t *h, const char *text);

/* The next line to show: chat ("NAME: text", this pilot's own too), and
 * pilots who came and went.  1 with one (cut to fit; 256 bytes always do),
 * 0 with none. */
int wclobby_hall_take_line(wclobby_hall_t *h, char *line, size_t size);

/* Pilots in the lobby, this one included; 0 when not in it. */
int wclobby_hall_pilots(wclobby_hall_t *h);

/* "Join open game": asks every pilot here for a room with a free seat.  The
 * answers come within about ten seconds: take_room gives each (1), 0 while
 * more may come, -1 once the question is over. */
void wclobby_hall_ask_rooms(wclobby_hall_t *h);
int wclobby_hall_take_room(wclobby_hall_t *h, char *code, size_t code_size, char *game, size_t game_size,
                           int *free_seats);

#ifdef __cplusplus
}
#endif

#endif
