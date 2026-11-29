//! The public lobby of the browser page (web/hall.js) for a native pilot:
//! a seat in the row of lobbies WC-LOBBY, WC-LOBBY0, ..., one data channel
//! "hall" to every other pilot there, and the page's messages on it as JSON
//! text: hello, chat, and the question for open rooms with its answers.
//!
//! The connection is hall.js's own (HallNet), not lobbylink's client: the
//! direct path first and the TURN relay only once that has failed, a text
//! sign of life to the server so that the seat is not claimed, a silent
//! pilot's seat claimed when a lobby is full.  The rules are initHall's, for
//! what this pilot says and for what arrives (src/chatfilter.rs).
//!
//! One thread owns a tokio runtime and the actor below; the C side reads and
//! writes a board under a mutex and queues commands, never waiting.

use std::collections::{HashMap, HashSet, VecDeque};
use std::ffi::{c_char, CStr};
use std::os::raw::c_int;
use std::sync::{Arc, Mutex, MutexGuard};
use std::time::{Duration, Instant};

use futures_util::stream::{SplitSink, SplitStream};
use futures_util::{SinkExt, StreamExt};
use serde_json::{json, Value};
use tokio::net::TcpStream;
use tokio::sync::mpsc;
use tokio::task::JoinHandle;
use tokio_tungstenite::tungstenite::client::IntoClientRequest;
use tokio_tungstenite::tungstenite::http::header::ORIGIN;
use tokio_tungstenite::tungstenite::Message;
use tokio_tungstenite::{connect_async, MaybeTlsStream, WebSocketStream};
use webrtc::api::API;
use webrtc::data_channel::data_channel_init::RTCDataChannelInit;
use webrtc::data_channel::data_channel_message::DataChannelMessage;
use webrtc::data_channel::RTCDataChannel;
use webrtc::ice_transport::ice_candidate::{RTCIceCandidate, RTCIceCandidateInit};
use webrtc::ice_transport::ice_server::RTCIceServer;
use webrtc::peer_connection::configuration::RTCConfiguration;
use webrtc::peer_connection::peer_connection_state::RTCPeerConnectionState;
use webrtc::peer_connection::sdp::session_description::RTCSessionDescription;
use webrtc::peer_connection::signaling_state::RTCSignalingState;
use webrtc::peer_connection::RTCPeerConnection;

use crate::chatfilter::{
    check_message, check_name, is_lobby_code, line_every, lobby_code, Bucket, Refusal, GAME_TAGS,
    LOBBY_CODE, MAX_NAME, RATE_BURST,
};
use crate::{log, write_err, LOG_ERROR, LOG_EVENT, LOG_INFO};

// hall.js's numbers.
const SEATS: u16 = 32;
const CLAIM_SEATS: usize = 256;
const LOBBIES: usize = 32;
const CLAIM_BATCH: usize = 32;
const OFFER_SPREAD_MS: f64 = 25.0;
const OFFER_SPREAD_MAX_MS: f64 = 6000.0;
const CLAIM_AFTER_MS: u64 = 150_000;
const HEARTBEAT: Duration = Duration::from_millis(25_000);
const CONNECT_TIMEOUT: Duration = Duration::from_millis(20_000);
const DIRECT_WAIT_MS: f64 = 12_000.0;
const RELAY_WAIT_MS: f64 = 30_000.0;
const MAX_ATTEMPTS: u32 = 3;
const MAX_WIRE: usize = 600;
const REPLAY_AGE_MS: f64 = 15.0 * 60_000.0;
const REPLAY_EVERY_MS: f64 = 60_000.0;
const ROOMS_WAIT_MS: f64 = 2500.0;
const LINKS_WAIT_MS: f64 = 8000.0;

/// Lines kept for the game to read (the page's log keeps as many).
const LINES_KEPT: usize = 200;
/// A pilot whose link closed and who is not back within this is said to have left.
const DEPARTURE_GRACE_MS: f64 = 20_000.0;
const CLOSE_TIMEOUT: Duration = Duration::from_secs(3);

const SAY_SENT: c_int = 0;
const SAY_OUT: c_int = -1;
const SAY_WAIT: c_int = -2;
const SAY_RULES: c_int = -3;

type Ws = WebSocketStream<MaybeTlsStream<TcpStream>>;
type WsTx = SplitSink<Ws, Message>;
type WsRx = SplitStream<Ws>;

#[derive(Debug)]
struct Fail {
    code: String,
    message: String,
}

fn fail(code: &str, message: impl Into<String>) -> Fail {
    Fail { code: code.to_string(), message: message.into() }
}

// -- small things -----------------------------------------------------------------

struct Rng(u64);

impl Rng {
    fn new() -> Self {
        let t = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .map(|d| d.as_nanos() as u64)
            .unwrap_or(0);
        let here = &t as *const u64 as u64;
        Rng(t ^ here.rotate_left(32) ^ std::process::id() as u64)
    }
    fn next(&mut self) -> u64 {
        self.0 = self.0.wrapping_add(0x9e37_79b9_7f4a_7c15);
        let mut z = self.0;
        z = (z ^ (z >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
        z ^ (z >> 31)
    }
    fn unit(&mut self) -> f64 {
        (self.next() >> 11) as f64 / (1u64 << 53) as f64
    }
    fn shuffled(&mut self, n: usize) -> Vec<usize> {
        let mut a: Vec<usize> = (0..n).collect();
        for i in (1..n).rev() {
            let j = (self.next() % (i as u64 + 1)) as usize;
            a.swap(i, j);
        }
        a
    }
    // Math.random().toString(36).slice(2, 10)
    fn word(&mut self) -> String {
        (0..8).map(|_| char::from_digit((self.next() % 36) as u32, 36).unwrap_or('0')).collect()
    }
}

// JavaScript's truthiness, for the flags of a message.
fn truthy(v: &Value) -> bool {
    match v {
        Value::Null => false,
        Value::Bool(b) => *b,
        Value::Number(n) => n.as_f64().is_some_and(|f| f != 0.0),
        Value::String(s) => !s.is_empty(),
        _ => true,
    }
}

// JavaScript's Number(v), for the numbers of a message.
fn number(v: &Value) -> f64 {
    match v {
        Value::Null => 0.0,
        Value::Bool(b) => *b as u8 as f64,
        Value::Number(n) => n.as_f64().unwrap_or(f64::NAN),
        Value::String(s) if s.trim().is_empty() => 0.0,
        Value::String(s) => s.trim().parse().unwrap_or(f64::NAN),
        _ => f64::NAN,
    }
}

fn js_len(s: &str) -> usize {
    s.encode_utf16().count()
}

/// The digits after `after` in a server's message ("exceeds limit 32").
fn number_after(message: &str, after: &str) -> Option<usize> {
    let rest = &message[message.find(after)? + after.len()..];
    let digits: String = rest.chars().take_while(char::is_ascii_digit).collect();
    digits.parse().ok()
}

/// "https://host/path" -> "wss://host/path/ws", as hall.js's signalingUrl.
fn signaling_url(server: &str) -> Result<String, Fail> {
    let bad = || fail("invalid-server-url", format!("invalid server URL: {server}"));
    let (scheme, rest) = server.split_once("://").ok_or_else(bad)?;
    let scheme = match scheme.to_ascii_lowercase().as_str() {
        "http" | "ws" => "ws",
        "https" | "wss" => "wss",
        other => return Err(fail("invalid-server-url", format!("unsupported scheme {other}: in the lobby server's address"))),
    };
    let rest = rest.split(['#', '?']).next().unwrap_or("");
    let (authority, path) = rest.find('/').map_or((rest, ""), |i| (&rest[..i], &rest[i..]));
    if authority.is_empty() {
        return Err(bad());
    }
    let path = path.trim_end_matches('/');
    Ok(if path.ends_with("/ws") { format!("{scheme}://{authority}{path}") } else { format!("{scheme}://{authority}{path}/ws") })
}

fn default_origin(ws_url: &str) -> String {
    let (scheme, rest) = ws_url.split_once("://").unwrap_or(("wss", ws_url));
    let authority = rest.split('/').next().unwrap_or(rest);
    format!("{}://{authority}", if scheme == "ws" { "http" } else { "https" })
}

fn valid_code(code: &str) -> bool {
    (4..=64).contains(&code.len()) && code.bytes().all(|c| c.is_ascii_alphanumeric() || c == b'_' || c == b'-')
}

// -- what the C side sees ----------------------------------------------------------

struct OwnRoom {
    code: String,
    game: String,
    free: i32,
}

struct Board {
    /// In the lobby (also while the seat is being taken again).
    inside: bool,
    /// Pilots linked to this one.
    others: usize,
    /// The callsign shown.
    name: String,
    lines: VecDeque<String>,
    room: Option<OwnRoom>,
    rooms: VecDeque<(String, String, i32)>,
    /// A question for open rooms is out.
    asking: bool,
    /// What this pilot may still say.
    mine: Bucket,
}

impl Board {
    fn line(&mut self, text: String) {
        if self.lines.len() >= LINES_KEPT {
            self.lines.pop_front();
        }
        self.lines.push_back(text);
    }
}

struct Shared {
    t0: Instant,
    board: Mutex<Board>,
}

impl Shared {
    fn board(&self) -> MutexGuard<'_, Board> {
        self.board.lock().unwrap_or_else(|e| e.into_inner())
    }
    fn now(&self) -> f64 {
        self.t0.elapsed().as_secs_f64() * 1000.0
    }
}

enum Cmd {
    Say(String),
    AskRooms,
    Leave,
}

pub struct Hall {
    shared: Arc<Shared>,
    cmd_tx: mpsc::UnboundedSender<Cmd>,
    done_rx: std::sync::mpsc::Receiver<()>,
}

// -- taking a seat -------------------------------------------------------------------

#[derive(Clone)]
struct Row {
    url: String,
    origin: String,
    base: String,
}

struct Seat {
    tx: WsTx,
    rx: WsRx,
    joined: Value,
    seats: u16,
}

fn is_joined(m: &Value) -> bool {
    m["type"] == "joined"
}

fn code_of(m: &Value) -> &str {
    m["code"].as_str().unwrap_or("")
}

fn room_full() -> Value {
    json!({ "type": "error", "code": "room-full", "message": "every seat is taken" })
}

// The server answers every question with "joined" or an error, in order,
// so several go at once; after a "joined" the rest are "already-joined".
struct Asker {
    tx: WsTx,
    rx: WsRx,
    seats: u16,
    rng: Rng,
}

impl Asker {
    async fn ask_all(&mut self, msgs: Vec<Value>) -> Result<Vec<Value>, Fail> {
        for m in &msgs {
            self.tx
                .send(Message::text(m.to_string()))
                .await
                .map_err(|e| fail("connection-failed", format!("no connection to the lobby server: {e}")))?;
        }
        let deadline = tokio::time::Instant::now() + CONNECT_TIMEOUT;
        let mut got = Vec::new();
        loop {
            let next = tokio::time::timeout_at(deadline, self.rx.next())
                .await
                .map_err(|_| fail("connect-timeout", "the lobby server did not answer"))?;
            match next {
                Some(Ok(Message::Text(text))) => {
                    let Ok(m) = serde_json::from_str::<Value>(text.as_str()) else { continue };
                    if m["type"] != "joined" && m["type"] != "error" {
                        continue;
                    }
                    let joined = is_joined(&m);
                    got.push(m);
                    if joined || got.len() == msgs.len() {
                        return Ok(got);
                    }
                }
                Some(Ok(Message::Close(_))) | None => {
                    return Err(fail("connection-closed", "the lobby server closed the connection"))
                }
                Some(Ok(_)) => {}
                Some(Err(e)) => return Err(fail("connection-failed", format!("no connection to the lobby server: {e}"))),
            }
        }
    }

    async fn ask(&mut self, m: Value) -> Result<Value, Fail> {
        Ok(self.ask_all(vec![m]).await?.pop().unwrap_or(Value::Null))
    }

    async fn join(&mut self, code: &str, token: &str) -> Result<Value, Fail> {
        let mut m = json!({
            "type": "join",
            "code": code,
            "create": {
                "maxPlayers": self.seats, "waitUntilFull": false, "allowLateJoin": true, "allowReconnect": true,
                "allowReplacement": true, "reconnectPolicy": "token-or-claim-after-timeout", "claimAfterMs": CLAIM_AFTER_MS,
            },
        });
        if !token.is_empty() {
            m["resumeToken"] = token.into();
        }
        self.ask(m).await
    }

    // A full lobby: the seat of a pilot silent too long, if there is one
    // (asked for a batch at a time, in no order).
    async fn claim(&mut self, code: &str) -> Result<Value, Fail> {
        let mut seats = CLAIM_SEATS;
        let ids = self.rng.shuffled(CLAIM_SEATS);
        for batch in ids.chunks(CLAIM_BATCH) {
            let msgs: Vec<Value> = batch
                .iter()
                .filter(|&&id| id < seats)
                .map(|&id| json!({ "type": "claim-slot", "code": code, "playerId": id }))
                .collect();
            if msgs.is_empty() {
                continue;
            }
            let answers = self.ask_all(msgs).await?;
            if let Some(won) = answers.iter().find(|m| is_joined(m)) {
                return Ok(won.clone());
            }
            for m in &answers {
                let message = m["message"].as_str().unwrap_or("");
                match code_of(m) {
                    "invalid-target" if number_after(message, "out of range 0..").is_some() => {
                        seats = seats.min(number_after(message, "out of range 0..").unwrap_or(0) + 1);
                    }
                    "room-not-found" => return self.join(code, "").await,
                    "slot-not-claimable" => {}
                    _ => return Ok(room_full()),
                }
            }
        }
        Ok(room_full())
    }

    async fn seat_in(&mut self, code: &str, token: &str) -> Result<Value, Fail> {
        let mut r = self.join(code, token).await?;
        // (A server set up with fewer seats to a room says how many.)
        if code_of(&r) == "invalid-create" {
            if let Some(limit) = number_after(r["message"].as_str().unwrap_or(""), "exceeds limit ") {
                if limit >= 2 {
                    self.seats = limit.min(u16::MAX as usize) as u16;
                    r = self.join(code, token).await?;
                }
            }
        }
        if !is_joined(&r) && code_of(&r) == "room-full" {
            return self.claim(code).await;
        }
        Ok(r)
    }
}

// The seat this pilot had (its token) while it may still be its own, or one
// in the first lobby of the row that has one.
async fn take_seat(row: Row, code: String, token: String, seats: u16) -> Result<Seat, Fail> {
    let mut request = row
        .url
        .as_str()
        .into_client_request()
        .map_err(|e| fail("invalid-server-url", format!("cannot request {}: {e}", row.url)))?;
    if !row.origin.is_empty() {
        let value = row.origin.parse().map_err(|_| fail("invalid-server-url", format!("invalid origin: {}", row.origin)))?;
        request.headers_mut().insert(ORIGIN, value);
    }
    let (ws, _) = tokio::time::timeout(CONNECT_TIMEOUT, connect_async(request))
        .await
        .map_err(|_| fail("connect-timeout", "the lobby server did not answer"))?
        .map_err(|e| fail("connection-failed", format!("no connection to the lobby server: {e}")))?;
    let (tx, rx) = ws.split();
    let mut asker = Asker { tx, rx, seats, rng: Rng::new() };
    let mut r = if token.is_empty() { room_full() } else { asker.seat_in(&code, &token).await? };
    let mut n = 0;
    while n < LOBBIES && !is_joined(&r) && code_of(&r) == "room-full" {
        r = asker.seat_in(&lobby_code(n, &row.base), "").await?;
        n += 1;
    }
    if !is_joined(&r) {
        let code = code_of(&r);
        let message = if code == "room-full" { "every lobby is full" } else { r["message"].as_str().unwrap_or("the lobby server refused") };
        return Err(fail(if code.is_empty() { "error" } else { code }, message));
    }
    Ok(Seat { tx: asker.tx, rx: asker.rx, joined: r, seats: asker.seats })
}

// -- the pilots ------------------------------------------------------------------------

#[derive(Clone, Copy, Default)]
struct Slot {
    occupied: bool,
    connected: bool,
}

fn slots(count: usize, players: &Value) -> Vec<Slot> {
    let mut out = vec![Slot::default(); count];
    for p in players.as_array().into_iter().flatten() {
        let Some(id) = p["id"].as_u64() else { continue };
        if let Some(s) = out.get_mut(id as usize) {
            *s = Slot { occupied: truthy(&p["occupied"]), connected: truthy(&p["connected"]) };
        }
    }
    out
}

// The server's set, and the direct one: its STUN servers, or STUN on its
// TURN servers' ports (a TURN server answers STUN there).
fn ice_servers(list: &Value) -> (Vec<RTCIceServer>, Vec<RTCIceServer>) {
    let all: Vec<RTCIceServer> = list
        .as_array()
        .into_iter()
        .flatten()
        .map(|s| RTCIceServer {
            urls: match &s["urls"] {
                Value::String(u) => vec![u.clone()],
                Value::Array(a) => a.iter().filter_map(|u| u.as_str().map(str::to_string)).collect(),
                _ => Vec::new(),
            },
            username: s["username"].as_str().unwrap_or("").to_string(),
            credential: s["credential"].as_str().unwrap_or("").to_string(),
        })
        .collect();
    let stun = |u: &String| u.starts_with("stun:") || u.starts_with("stuns:");
    let mut direct: Vec<RTCIceServer> = all.iter().filter(|s| s.urls.iter().all(stun)).cloned().collect();
    if direct.is_empty() {
        let mut urls: Vec<String> = Vec::new();
        for u in all.iter().flat_map(|s| s.urls.iter()) {
            if let Some(rest) = u.strip_prefix("turn:") {
                let url = format!("stun:{}", rest.split('?').next().unwrap_or(rest));
                if !urls.contains(&url) {
                    urls.push(url);
                }
            }
        }
        if !urls.is_empty() {
            direct.push(RTCIceServer { urls, ..Default::default() });
        }
    }
    (all, direct)
}

struct Link {
    epoch: u64,
    pc: Arc<RTCPeerConnection>,
    dc: Arc<RTCDataChannel>,
    initiator: bool,
    attempt: u32,
    open: bool,
    timer: Option<JoinHandle<()>>,
    /// Candidates that came before the remote description; None once it is set.
    pending: Option<Vec<Value>>,
}

/// A pilot the game was told of, and since when its link is closed.
struct Known {
    name: String,
    gone_at: Option<f64>,
}

struct Ask {
    n: String,
    asked: usize,
    answered: HashSet<u16>,
    codes: HashSet<String>,
    requested: f64,
    sent: Option<f64>,
}

enum Internal {
    Ws { conn: u64, text: String },
    WsClosed { conn: u64 },
    Joined(Result<Seat, Fail>),
    Reconnect,
    OfferDue { id: u16, token: u64 },
    Retry { id: u16, attempt: u32 },
    LinkTimeout { id: u16, epoch: u64 },
    Ice { id: u16, epoch: u64, candidate: Value },
    State { id: u16, epoch: u64, state: RTCPeerConnectionState },
    Open { id: u16, epoch: u64 },
    Closed { id: u16, epoch: u64 },
    Text { id: u16, epoch: u64, text: String },
}

fn later(itx: &mpsc::UnboundedSender<Internal>, ms: f64, ev: Internal) -> JoinHandle<()> {
    let itx = itx.clone();
    tokio::spawn(async move {
        tokio::time::sleep(Duration::from_secs_f64(ms.max(0.0) / 1000.0)).await;
        let _ = itx.send(ev);
    })
}

async fn read_ws(mut rx: WsRx, conn: u64, itx: mpsc::UnboundedSender<Internal>) {
    loop {
        match rx.next().await {
            Some(Ok(Message::Text(text))) => {
                if itx.send(Internal::Ws { conn, text: text.as_str().to_string() }).is_err() {
                    return;
                }
            }
            Some(Ok(Message::Close(_))) | Some(Err(_)) | None => {
                let _ = itx.send(Internal::WsClosed { conn });
                return;
            }
            Some(Ok(_)) => {}
        }
    }
}

// -- the actor ---------------------------------------------------------------------------

struct Net {
    shared: Arc<Shared>,
    itx: mpsc::UnboundedSender<Internal>,
    api: API,
    row: Row,
    code: String,
    seats: u16,
    name: Result<String, Refusal>,
    tag: String,
    self_id: u16,
    players: Vec<Slot>,
    token: String,
    ice_all: Vec<RTCIceServer>,
    ice_direct: Vec<RTCIceServer>,
    ws: Option<WsTx>,
    /// The socket's number: what an older socket's reader says is not heard.
    conn: u64,
    connecting: Option<JoinHandle<()>>,
    links: HashMap<u16, Link>,
    epochs: u64,
    soon: HashMap<u16, (u64, JoinHandle<()>)>,
    soon_tokens: u64,
    /// The callsigns from the pilots' hellos.
    pilots: HashMap<u16, String>,
    known: HashMap<u16, Known>,
    buckets: HashMap<u16, Bucket>,
    hellos: HashMap<u16, Bucket>,
    replays: HashMap<u16, f64>,
    shown: HashMap<u16, String>,
    askers: HashMap<u16, Bucket>,
    ask: Option<Ask>,
    last_line: Option<(String, f64)>,
    retries: u32,
    out: bool,
    rng: Rng,
}

impl Net {
    fn now(&self) -> f64 {
        self.shared.now()
    }

    fn fallback(id: u16) -> String {
        format!("Pilot {}", id as u32 + 1)
    }

    fn my_name(&self) -> String {
        self.name.clone().unwrap_or_else(|_| Self::fallback(self.self_id))
    }

    fn my_tag(&self) -> &str {
        if GAME_TAGS.contains(&self.tag.as_str()) { &self.tag } else { "" }
    }

    fn slot(&self, id: u16) -> Slot {
        self.players.get(id as usize).copied().unwrap_or_default()
    }

    fn is_open(&self, id: u16) -> bool {
        self.links.get(&id).is_some_and(|l| l.open)
    }

    /// The pilots here linked to this one (the page's others()).
    fn others(&self) -> Vec<u16> {
        (0..self.players.len() as u16)
            .filter(|&id| id != self.self_id && self.slot(id).occupied && self.is_open(id))
            .collect()
    }

    fn there(&self) -> usize {
        (0..self.players.len() as u16)
            .filter(|&id| id != self.self_id && self.slot(id).occupied && self.slot(id).connected)
            .count()
    }

    fn every(&self, receiving: bool) -> f64 {
        line_every(self.others().len() + 1, receiving)
    }

    fn publish(&self) {
        let others = self.others().len();
        self.shared.board().others = others;
    }

    fn line(&self, text: String) {
        log(LOG_EVENT, format!("hall: {text}"));
        self.shared.board().line(text);
    }

    fn is_lobby(&self, code: &str) -> bool {
        is_lobby_code(code, &self.row.base) || is_lobby_code(code, LOBBY_CODE)
    }

    async fn ws_send(&mut self, text: String) {
        if let Some(tx) = self.ws.as_mut() {
            // (A dead socket's reader reports it.)
            let _ = tx.send(Message::text(text)).await;
        }
    }

    async fn signal(&mut self, to: u16, payload: Value) {
        self.ws_send(json!({ "type": "signal", "to": to, "payload": payload }).to_string()).await;
    }

    async fn send(&self, id: u16, text: &str) -> bool {
        match self.links.get(&id) {
            Some(l) if l.open => l.dc.send_text(text.to_string()).await.is_ok(),
            _ => false,
        }
    }

    async fn broadcast(&self, text: &str) {
        for id in 0..self.players.len() as u16 {
            if id != self.self_id {
                self.send(id, text).await;
            }
        }
    }

    // -- the seat ----------------------------------------------------------------------

    fn adopt(&mut self, seat: Seat) {
        let j = seat.joined;
        self.seats = seat.seats;
        if let Some(code) = j["code"].as_str() {
            self.code = code.to_string();
        }
        self.self_id = j["selfId"].as_u64().unwrap_or(0) as u16;
        let max = j["maxPlayers"].as_u64().unwrap_or(0) as usize;
        self.token = j["resumeToken"].as_str().unwrap_or("").to_string();
        self.players = slots(max, &j["players"]);
        (self.ice_all, self.ice_direct) = ice_servers(&j["iceServers"]);
        self.conn += 1;
        tokio::spawn(read_ws(seat.rx, self.conn, self.itx.clone()));
        self.ws = Some(seat.tx);
        // The lower seat offers: to everybody above who is there now; those
        // below offer to us when the server tells them we came.
        for id in self.links.keys().copied().collect::<Vec<_>>() {
            self.drop_link(id);
        }
        for id in 0..self.players.len() as u16 {
            let s = self.slot(id);
            if id > self.self_id && s.occupied && s.connected {
                self.offer_soon(id);
            }
        }
        {
            let mut b = self.shared.board();
            b.inside = true;
            b.name = self.my_name();
        }
        self.publish();
        log(LOG_INFO, format!("hall: in {} as pilot {} of {max}", self.code, self.self_id as u32 + 1));
    }

    fn offer_soon(&mut self, id: u16) {
        if let Some((_, h)) = self.soon.remove(&id) {
            h.abort();
        }
        let crowd = self.players.iter().filter(|p| p.occupied).count() as f64;
        let ms = self.rng.unit() * OFFER_SPREAD_MAX_MS.min(OFFER_SPREAD_MS * crowd);
        self.soon_tokens += 1;
        let token = self.soon_tokens;
        let h = later(&self.itx, ms, Internal::OfferDue { id, token });
        self.soon.insert(id, (token, h));
    }

    fn forget_offers(&mut self) {
        for (_, (_, h)) in self.soon.drain() {
            h.abort();
        }
    }

    // The seat is gone, or the socket is: the links to the others stay up
    // unless the server ended the room or gave the seat away.
    fn lost(&mut self, code: &str, message: &str) {
        let gone = matches!(code, "replaced" | "session-superseded" | "room-expired");
        if let Some(mut tx) = self.ws.take() {
            tokio::spawn(async move {
                let _ = tx.close().await;
            });
        }
        self.conn += 1;
        self.forget_offers();
        if gone {
            self.token.clear();
            for id in self.links.keys().copied().collect::<Vec<_>>() {
                self.drop_link(id);
            }
            self.publish();
        }
        log(LOG_INFO, format!("hall: {code}: {message}"));
        if code == "session-superseded" {
            self.go_out("The lobby is open elsewhere with this seat: left it here.");
            return;
        }
        self.seat_lost(code);
    }

    // Take a seat again, soon and then less and less often.
    fn seat_lost(&mut self, code: &str) {
        let delay = if code == "room-expired" {
            500.0 + self.rng.unit() * 2500.0
        } else {
            (2000.0 * 2f64.powi(self.retries.min(8) as i32)).min(30_000.0) * (0.7 + 0.6 * self.rng.unit())
        };
        self.retries += 1;
        later(&self.itx, delay, Internal::Reconnect);
    }

    fn reconnect(&mut self) {
        if self.out || self.connecting.is_some() || self.ws.is_some() {
            return;
        }
        let (row, code, token, seats, itx) = (self.row.clone(), self.code.clone(), self.token.clone(), self.seats, self.itx.clone());
        self.connecting = Some(tokio::spawn(async move {
            let r = take_seat(row, code, token, seats).await;
            let _ = itx.send(Internal::Joined(r));
        }));
    }

    fn rejoined(&mut self, r: Result<Seat, Fail>) {
        self.connecting = None;
        match r {
            Ok(seat) if !self.out => {
                self.adopt(seat);
                self.retries = 0;
            }
            Ok(_) => {}
            Err(f) if f.code == "room-full" => self.go_out("Every lobby is full: left the lobby."),
            Err(f) => {
                log(LOG_INFO, format!("hall: {}: {}", f.code, f.message));
                self.seat_lost(&f.code);
            }
        }
    }

    fn go_out(&mut self, why: &str) {
        self.out = true;
        self.line(why.to_string());
        self.shared.board().inside = false;
    }

    async fn server_says(&mut self, m: Value) {
        let id = m["playerId"].as_u64().map(|v| v as u16);
        match m["type"].as_str().unwrap_or("") {
            "player-joined" => {
                if m["players"].is_array() {
                    self.players = slots(self.players.len(), &m["players"]);
                }
                if let Some(id) = id {
                    self.peer_came(id, true);
                }
            }
            kind @ ("player-rejoined" | "player-replaced") => {
                let Some(id) = id else { return };
                if let Some(s) = self.players.get_mut(id as usize) {
                    *s = Slot { occupied: true, connected: true };
                }
                self.peer_came(id, kind == "player-replaced");
            }
            "player-left" => {
                let Some(id) = id else { return };
                let explicit = m["reason"] == "explicit-leave";
                if let Some(s) = self.players.get_mut(id as usize) {
                    s.connected = false;
                    if explicit {
                        s.occupied = false;
                    }
                }
                // (Only its socket to the server may be gone: an open channel stays.)
                if explicit {
                    if let Some((_, h)) = self.soon.remove(&id) {
                        h.abort();
                    }
                    self.drop_link(id);
                    self.departed(id);
                }
                self.publish();
            }
            "signal" => {
                if let Some(from) = m["from"].as_u64() {
                    self.signal_from(from as u16, &m["payload"]).await;
                }
            }
            "error" => {
                let code = m["code"].as_str().unwrap_or("");
                let message = m["message"].as_str().unwrap_or(code);
                match code {
                    // (the answer to our sign of life, and to the seats asked for after the one we got)
                    "invalid-message" | "already-joined" => {}
                    "replaced" | "session-superseded" | "room-expired" | "slow-consumer" => self.lost(code, message),
                    _ => log(LOG_EVENT, format!("hall: the server says {code}: {message}")),
                }
            }
            _ => {}
        }
    }

    // `fresh`: another pilot took the seat.
    fn peer_came(&mut self, id: u16, fresh: bool) {
        if id == self.self_id {
            return;
        }
        if fresh {
            self.departed(id);
        }
        self.drop_link(id);
        self.publish();
        if self.self_id < id {
            self.offer_soon(id);
        }
    }

    // -- links ---------------------------------------------------------------------------

    async fn make_link(&mut self, id: u16, initiator: bool, relay: bool) -> Result<(), webrtc::Error> {
        self.drop_link(id);
        self.epochs += 1;
        let epoch = self.epochs;
        let config = RTCConfiguration {
            ice_servers: if relay { self.ice_all.clone() } else { self.ice_direct.clone() },
            ..Default::default()
        };
        let pc = Arc::new(self.api.new_peer_connection(config).await?);
        let init = RTCDataChannelInit { ordered: Some(true), negotiated: Some(1), ..Default::default() };
        let dc = pc.create_data_channel("hall", Some(init)).await?;

        let itx = self.itx.clone();
        pc.on_ice_candidate(Box::new(move |candidate: Option<RTCIceCandidate>| {
            let itx = itx.clone();
            Box::pin(async move {
                let Some(candidate) = candidate else { return };
                if let Ok(value) = candidate.to_json().map(|init| serde_json::to_value(init).unwrap_or(Value::Null)) {
                    let _ = itx.send(Internal::Ice { id, epoch, candidate: value });
                }
            })
        }));
        let itx = self.itx.clone();
        pc.on_peer_connection_state_change(Box::new(move |state| {
            let itx = itx.clone();
            Box::pin(async move {
                let _ = itx.send(Internal::State { id, epoch, state });
            })
        }));
        let itx = self.itx.clone();
        dc.on_open(Box::new(move || {
            Box::pin(async move {
                let _ = itx.send(Internal::Open { id, epoch });
            })
        }));
        let itx = self.itx.clone();
        dc.on_close(Box::new(move || {
            let itx = itx.clone();
            Box::pin(async move {
                let _ = itx.send(Internal::Closed { id, epoch });
            })
        }));
        let itx = self.itx.clone();
        dc.on_message(Box::new(move |msg: DataChannelMessage| {
            let itx = itx.clone();
            Box::pin(async move {
                // (The page's messages are text; anything else is not one.)
                if msg.is_string {
                    let text = String::from_utf8_lossy(&msg.data).into_owned();
                    let _ = itx.send(Internal::Text { id, epoch, text });
                }
            })
        }));
        self.links.insert(id, Link { epoch, pc, dc, initiator, attempt: 0, open: false, timer: None, pending: Some(Vec::new()) });
        Ok(())
    }

    fn current(&self, id: u16, epoch: u64) -> bool {
        self.links.get(&id).is_some_and(|l| l.epoch == epoch)
    }

    fn drop_link(&mut self, id: u16) {
        let Some(link) = self.links.remove(&id) else { return };
        if let Some(t) = link.timer {
            t.abort();
        }
        let (pc, dc) = (link.pc, link.dc);
        tokio::spawn(async move {
            let _ = dc.close().await;
            let _ = pc.close().await;
        });
        if link.open {
            self.link_closed(id);
        }
    }

    async fn offer(&mut self, id: u16, attempt: u32) {
        if self.out {
            return;
        }
        if let Err(e) = self.make_link(id, true, attempt > 0).await {
            log(LOG_ERROR, format!("hall: no offer to pilot {}: {e}", id as u32 + 1));
            return;
        }
        let wait = if attempt > 0 { RELAY_WAIT_MS } else { DIRECT_WAIT_MS };
        let timer = later(&self.itx, wait, Internal::LinkTimeout { id, epoch: self.epochs });
        let Some(link) = self.links.get_mut(&id) else { return };
        link.attempt = attempt;
        link.timer = Some(timer);
        let pc = link.pc.clone();
        let sdp = async {
            let offer = pc.create_offer(None).await?;
            pc.set_local_description(offer).await?;
            Ok::<_, webrtc::Error>(pc.local_description().await.map(|d| d.sdp))
        }
        .await;
        match sdp {
            Ok(Some(sdp)) => self.signal(id, json!({ "kind": "offer", "sdp": sdp, "relay": attempt > 0 })).await,
            Ok(None) => {}
            Err(e) => log(LOG_ERROR, format!("hall: no offer to pilot {}: {e}", id as u32 + 1)),
        }
    }

    // The offering side tries again, the next time with the relay.
    fn link_failed(&mut self, id: u16, epoch: u64) {
        let Some(link) = self.links.get(&id) else { return };
        if link.epoch != epoch || self.out {
            return;
        }
        let (next, offers) = (link.attempt + 1, link.initiator);
        log(LOG_EVENT, format!("hall: the link to pilot {} failed (attempt {})", id as u32 + 1, link.attempt + 1));
        self.drop_link(id);
        self.publish();
        if offers && next < MAX_ATTEMPTS {
            later(&self.itx, 500.0 * next as f64, Internal::Retry { id, attempt: next });
        }
    }

    async fn signal_from(&mut self, from: u16, payload: &Value) {
        if self.out || from == self.self_id {
            return;
        }
        let why = match payload["kind"].as_str().unwrap_or("") {
            "offer" => {
                if self.self_id < from {
                    return; // (we offer to those above us)
                }
                let sdp = payload["sdp"].as_str().unwrap_or("").to_string();
                self.answer(from, sdp, truthy(&payload["relay"])).await.err()
            }
            "answer" => {
                let Some(link) = self.links.get(&from) else { return };
                if link.pc.signaling_state() != RTCSignalingState::HaveLocalOffer {
                    return;
                }
                let pc = link.pc.clone();
                let sdp = payload["sdp"].as_str().unwrap_or("").to_string();
                let r = async { pc.set_remote_description(RTCSessionDescription::answer(sdp)?).await }.await;
                if r.is_ok() {
                    self.flush(from).await;
                }
                r.err()
            }
            "ice" => {
                let Some(link) = self.links.get_mut(&from) else { return };
                match link.pending.as_mut() {
                    Some(pending) => pending.push(payload["candidate"].clone()),
                    None => add_candidate(&link.pc.clone(), &payload["candidate"]).await,
                }
                None
            }
            _ => None,
        };
        if let Some(e) = why {
            log(LOG_ERROR, format!("hall: connecting to pilot {}: {e}", from as u32 + 1));
        }
    }

    async fn answer(&mut self, from: u16, sdp: String, relay: bool) -> Result<(), webrtc::Error> {
        self.make_link(from, false, relay).await?;
        let Some(pc) = self.links.get(&from).map(|l| l.pc.clone()) else { return Ok(()) };
        pc.set_remote_description(RTCSessionDescription::offer(sdp)?).await?;
        self.flush(from).await;
        let answer = pc.create_answer(None).await?;
        pc.set_local_description(answer).await?;
        if let Some(desc) = pc.local_description().await {
            self.signal(from, json!({ "kind": "answer", "sdp": desc.sdp })).await;
        }
        Ok(())
    }

    async fn flush(&mut self, id: u16) {
        let Some(link) = self.links.get_mut(&id) else { return };
        let queued = link.pending.take().unwrap_or_default();
        let pc = link.pc.clone();
        for c in &queued {
            add_candidate(&pc, c).await;
        }
    }

    // -- what goes over the links ------------------------------------------------------------

    async fn hello(&self, to: Option<u16>, reply: bool) {
        let m = json!({ "t": "hello", "name": self.my_name(), "game": self.my_tag(), "reply": reply, "build": "dev" }).to_string();
        match to {
            Some(id) => {
                self.send(id, &m).await;
            }
            None => self.broadcast(&m).await,
        }
    }

    async fn link_opened(&mut self, id: u16) {
        log(LOG_EVENT, format!("hall: linked to pilot {}", id as u32 + 1));
        self.hello(Some(id), false).await;
        // (A newcomer is told our last line while it is fresh.)
        if let Some((text, at)) = self.last_line.clone() {
            let age = self.now() - at;
            if age < REPLAY_AGE_MS {
                self.send(id, &json!({ "t": "chat", "text": text, "old": age.round() as u64 }).to_string()).await;
            }
        }
        self.publish();
    }

    fn link_closed(&mut self, id: u16) {
        log(LOG_EVENT, format!("hall: the link to pilot {} closed", id as u32 + 1));
        self.pilots.remove(&id);
        let now = self.now();
        if let Some(k) = self.known.get_mut(&id) {
            k.gone_at.get_or_insert(now);
        }
        self.publish();
    }

    // The game is told of a pilot once, and once more when it has gone.
    fn arrived(&mut self, id: u16, name: &str, tag: &str) {
        if let Some(k) = self.known.get_mut(&id).filter(|k| k.name == name) {
            k.gone_at = None;
            return;
        }
        // (The same pilot in another seat: the lobby was taken again.)
        let moved = self.known.iter().find(|(&o, k)| o != id && k.name == name && k.gone_at.is_some()).map(|(&o, _)| o);
        if let Some(o) = moved {
            self.known.remove(&o);
        }
        let came = if tag.is_empty() { format!("{name} entered the lobby") } else { format!("{name} ({tag}) entered the lobby") };
        match self.known.insert(id, Known { name: name.to_string(), gone_at: None }) {
            Some(old) if old.gone_at.is_none() => self.line(format!("{} is {name} now", old.name)),
            Some(old) => {
                self.line(format!("{} left the lobby", old.name));
                if moved.is_none() {
                    self.line(came);
                }
            }
            None if moved.is_none() => self.line(came),
            None => {}
        }
    }

    fn departed(&mut self, id: u16) {
        if let Some(k) = self.known.remove(&id) {
            self.line(format!("{} left the lobby", k.name));
        }
    }

    async fn from_pilot(&mut self, id: u16, raw: &str) {
        if js_len(raw) > MAX_WIRE {
            return;
        }
        let Ok(m) = serde_json::from_str::<Value>(raw) else { return };
        if !m.is_object() {
            return;
        }
        let now = self.now();
        match m["t"].as_str().unwrap_or("") {
            "hello" => {
                if !self.hellos.entry(id).or_insert_with(|| Bucket::new(4.0, now)).take(now, 2000.0) {
                    return;
                }
                let name = check_name(m["name"].as_str().unwrap_or("")).unwrap_or_else(|_| Self::fallback(id));
                let tag = m["game"].as_str().filter(|g| GAME_TAGS.contains(g)).unwrap_or("").to_string();
                self.arrived(id, &name, &tag);
                self.pilots.insert(id, name);
                if !truthy(&m["reply"]) {
                    self.hello(Some(id), true).await;
                }
            }
            "chat" => {
                let text = match check_message(m["text"].as_str().unwrap_or("")) {
                    Ok(t) => t,
                    Err(why) => {
                        log(LOG_EVENT, format!("hall: dropped a line from pilot {} ({why:?})", id as u32 + 1));
                        return;
                    }
                };
                let who = self.pilots.get(&id).cloned().unwrap_or_else(|| Self::fallback(id));
                if let Some(old) = m.get("old") {
                    // A line said before we came: one a minute from a seat, and
                    // not the one we have already.
                    let old = number(old);
                    let recent = self.replays.get(&id).is_some_and(|&at| now - at < REPLAY_EVERY_MS);
                    if !(0.0..=REPLAY_AGE_MS).contains(&old) || recent || self.shown.get(&id) == Some(&text) {
                        return;
                    }
                    self.replays.insert(id, now);
                    self.shown.insert(id, text.clone());
                    let ago = if old >= 60_000.0 { format!(" ({} min ago)", (old / 60_000.0).round()) } else { String::new() };
                    self.line(format!("{who}: {text}{ago}"));
                    return;
                }
                let every = self.every(true);
                if !self.buckets.entry(id).or_insert_with(|| Bucket::new(RATE_BURST, now)).take(now, every) {
                    log(LOG_EVENT, format!("hall: dropped a line from pilot {} (too many)", id as u32 + 1));
                    return;
                }
                self.shown.insert(id, text.clone());
                self.line(format!("{who}: {text}"));
            }
            "rooms?" => {
                // A pilot looks for an open game: our room when it has a free
                // seat, or a plain answer.
                let Some(n) = m["n"].as_str().filter(|n| js_len(n) <= 16) else { return };
                if !self.askers.entry(id).or_insert_with(|| Bucket::new(3.0, now)).take(now, 5000.0) {
                    return;
                }
                let mut answer = json!({ "t": "room", "n": n });
                if let Some(r) = self.shared.board().room.as_ref().filter(|r| r.free > 0) {
                    answer["code"] = r.code.clone().into();
                    answer["game"] = r.game.clone().into();
                    answer["free"] = r.free.into();
                }
                self.send(id, &answer.to_string()).await;
            }
            "room" => self.room_answer(id, &m),
            _ => {}
        }
    }

    // -- "Join open game" -----------------------------------------------------------------------

    fn room_answer(&mut self, id: u16, a: &Value) {
        let lobby = {
            let code = a["code"].as_str().unwrap_or("");
            self.is_lobby(code)
        };
        let Some(ask) = self.ask.as_mut() else { return };
        if ask.sent.is_none() || a["n"].as_str() != Some(ask.n.as_str()) || !ask.answered.insert(id) {
            return;
        }
        let code = a["code"].as_str().unwrap_or("");
        let free = number(&a["free"]);
        let game = a["game"].as_str().filter(|g| js_len(g) <= 16);
        if valid_code(code) && !lobby && check_message(code).is_ok() && free.fract() == 0.0 && (1.0..=255.0).contains(&free) {
            if let Some(game) = game {
                if ask.codes.insert(code.to_string()) {
                    self.shared.board().rooms.push_back((code.to_string(), game.to_string(), free as i32));
                }
            }
        }
        if ask.answered.len() >= ask.asked {
            self.finish_ask();
        }
    }

    fn ask_rooms(&mut self) {
        if self.ask.is_some() {
            return; // (one question at a time)
        }
        self.ask = Some(Ask {
            n: self.rng.word(),
            asked: 0,
            answered: HashSet::new(),
            codes: HashSet::new(),
            requested: self.now(),
            sent: None,
        });
        self.shared.board().asking = true;
    }

    // A pilot that has only just entered first gives its links to those
    // already there a few seconds.
    async fn ask_progress(&mut self) {
        let now = self.now();
        let (ready, others) = (self.others().len() >= self.there(), self.others());
        let Some(ask) = self.ask.as_mut() else { return };
        match ask.sent {
            None if ready || now - ask.requested >= LINKS_WAIT_MS => {
                ask.sent = Some(now);
                ask.asked = others.len();
                if others.is_empty() {
                    self.finish_ask();
                    return;
                }
                let m = json!({ "t": "rooms?", "n": ask.n }).to_string();
                for id in others {
                    self.send(id, &m).await;
                }
            }
            Some(at) if now - at >= ROOMS_WAIT_MS => self.finish_ask(),
            _ => {}
        }
    }

    fn finish_ask(&mut self) {
        let Some(ask) = self.ask.take() else { return };
        log(LOG_INFO, format!(
            "hall: asked {} pilots for an open game: {} answered, {} with a free seat",
            ask.asked, ask.answered.len(), ask.codes.len()
        ));
        self.shared.board().asking = false;
    }

    // -- the loop -----------------------------------------------------------------------------

    async fn command(&mut self, cmd: Cmd) {
        match cmd {
            Cmd::Say(text) => {
                self.last_line = Some((text.clone(), self.now()));
                self.broadcast(&json!({ "t": "chat", "text": text }).to_string()).await;
            }
            Cmd::AskRooms => {
                self.ask_rooms();
                self.ask_progress().await;
            }
            Cmd::Leave => {}
        }
    }

    async fn internal(&mut self, ev: Internal) {
        match ev {
            Internal::Ws { conn, text } => {
                if conn == self.conn {
                    if let Ok(m) = serde_json::from_str::<Value>(&text) {
                        self.server_says(m).await;
                    }
                }
            }
            Internal::WsClosed { conn } => {
                if conn == self.conn && self.ws.is_some() {
                    self.lost("connection-lost", "the connection to the lobby server was lost");
                }
            }
            Internal::Joined(r) => self.rejoined(r),
            Internal::Reconnect => self.reconnect(),
            Internal::OfferDue { id, token } => {
                if self.soon.get(&id).is_none_or(|(t, _)| *t != token) {
                    return;
                }
                self.soon.remove(&id);
                let s = self.slot(id);
                if !self.out && self.ws.is_some() && s.occupied && s.connected && !self.links.contains_key(&id) {
                    self.offer(id, 0).await;
                }
            }
            Internal::Retry { id, attempt } => {
                let s = self.slot(id);
                if !self.out && self.ws.is_some() && !self.links.contains_key(&id) && s.occupied && s.connected {
                    self.offer(id, attempt).await;
                }
            }
            Internal::LinkTimeout { id, epoch } => {
                if self.current(id, epoch) && !self.is_open(id) {
                    self.link_failed(id, epoch);
                }
            }
            Internal::Ice { id, epoch, candidate } => {
                if self.current(id, epoch) {
                    self.signal(id, json!({ "kind": "ice", "candidate": candidate })).await;
                }
            }
            Internal::State { id, epoch, state } => {
                if self.current(id, epoch) && state == RTCPeerConnectionState::Failed {
                    self.link_failed(id, epoch);
                }
            }
            Internal::Open { id, epoch } => {
                if !self.current(id, epoch) {
                    return;
                }
                if let Some(link) = self.links.get_mut(&id) {
                    link.open = true;
                    if let Some(t) = link.timer.take() {
                        t.abort();
                    }
                }
                self.link_opened(id).await;
            }
            Internal::Closed { id, epoch } => {
                if !self.current(id, epoch) {
                    return;
                }
                let was = self.links.get_mut(&id).map(|l| std::mem::replace(&mut l.open, false)).unwrap_or(false);
                if was {
                    self.link_closed(id);
                }
            }
            Internal::Text { id, epoch, text } => {
                if self.current(id, epoch) {
                    self.from_pilot(id, &text).await;
                }
            }
        }
    }

    async fn each_second(&mut self) {
        let now = self.now();
        let gone: Vec<u16> = self
            .known
            .iter()
            .filter(|(_, k)| k.gone_at.is_some_and(|at| now - at >= DEPARTURE_GRACE_MS))
            .map(|(&id, _)| id)
            .collect();
        for id in gone {
            self.departed(id);
        }
        self.ask_progress().await;
    }

    // Gives the seat back.
    async fn shutdown(&mut self) {
        self.out = true;
        if let Some(h) = self.connecting.take() {
            h.abort();
        }
        self.forget_offers();
        let ws = self.ws.take();
        let links: Vec<Link> = self.links.drain().map(|(_, l)| l).collect();
        let _ = tokio::time::timeout(CLOSE_TIMEOUT, async move {
            if let Some(mut tx) = ws {
                let _ = tx.send(Message::text(r#"{"type":"leave"}"#)).await;
                let _ = tx.close().await;
            }
            for link in links {
                let _ = link.dc.close().await;
                let _ = link.pc.close().await;
            }
        })
        .await;
        let mut b = self.shared.board();
        b.inside = false;
        b.others = 0;
        b.asking = false;
    }
}

async fn add_candidate(pc: &RTCPeerConnection, candidate: &Value) {
    if !candidate.is_object() {
        return; // (the end of the candidates)
    }
    if let Ok(init) = serde_json::from_value::<RTCIceCandidateInit>(candidate.clone()) {
        // (A candidate of an older attempt may not fit.)
        let _ = pc.add_ice_candidate(init).await;
    }
}

struct Entry {
    row: Row,
    name: String,
    tag: String,
}

async fn run(
    shared: Arc<Shared>,
    entry: Entry,
    ready_tx: std::sync::mpsc::Sender<Result<(), String>>,
    mut cmd_rx: mpsc::UnboundedReceiver<Cmd>,
) {
    let seat = match take_seat(entry.row.clone(), entry.row.base.clone(), String::new(), SEATS).await {
        Ok(seat) => seat,
        Err(f) => {
            let _ = ready_tx.send(Err(format!("{}: {}", f.code, f.message)));
            return;
        }
    };
    let (itx, mut irx) = mpsc::unbounded_channel();
    let typed: String = entry.name.trim().chars().take(MAX_NAME).collect();
    let mut net = Net {
        shared,
        itx,
        api: webrtc::api::APIBuilder::new().build(),
        code: entry.row.base.clone(),
        row: entry.row,
        seats: SEATS,
        name: check_name(&typed),
        tag: entry.tag,
        self_id: 0,
        players: Vec::new(),
        token: String::new(),
        ice_all: Vec::new(),
        ice_direct: Vec::new(),
        ws: None,
        conn: 0,
        connecting: None,
        links: HashMap::new(),
        epochs: 0,
        soon: HashMap::new(),
        soon_tokens: 0,
        pilots: HashMap::new(),
        known: HashMap::new(),
        buckets: HashMap::new(),
        hellos: HashMap::new(),
        replays: HashMap::new(),
        shown: HashMap::new(),
        askers: HashMap::new(),
        ask: None,
        last_line: None,
        retries: 0,
        out: false,
        rng: Rng::new(),
    };
    net.adopt(seat);
    let _ = ready_tx.send(Ok(()));

    let mut heartbeat = tokio::time::interval(HEARTBEAT);
    heartbeat.tick().await;
    let mut second = tokio::time::interval(Duration::from_secs(1));
    while !net.out {
        tokio::select! {
            cmd = cmd_rx.recv() => match cmd {
                None | Some(Cmd::Leave) => break,
                Some(cmd) => net.command(cmd).await,
            },
            Some(ev) = irx.recv() => net.internal(ev).await,
            // (The server counts any message as a sign of life and answers this one "invalid-message".)
            _ = heartbeat.tick() => net.ws_send(r#"{"type":"ping"}"#.to_string()).await,
            _ = second.tick() => net.each_second().await,
        }
    }
    net.shutdown().await;
    log(LOG_INFO, "hall: left");
}

// -- C API -----------------------------------------------------------------------------

unsafe fn text_of(p: *const c_char) -> Option<String> {
    (!p.is_null()).then(|| CStr::from_ptr(p).to_string_lossy().into_owned())
}

// Copies `s` into `out` (cut at a character, NUL-terminated).
unsafe fn copy_out(s: &str, out: *mut c_char, size: usize) {
    if out.is_null() || size == 0 {
        return;
    }
    let mut n = s.len().min(size - 1);
    while !s.is_char_boundary(n) {
        n -= 1;
    }
    std::ptr::copy_nonoverlapping(s.as_ptr(), out as *mut u8, n);
    *out.add(n) = 0;
}

/// # Safety
/// The strings must be NULL or NUL-terminated; `err` NULL or `err_len` writable bytes.
#[no_mangle]
pub unsafe extern "C" fn wclobby_hall_enter(
    server: *const c_char,
    origin: *const c_char,
    hall_code: *const c_char,
    name: *const c_char,
    game_tag: *const c_char,
    err: *mut c_char,
    err_len: usize,
) -> *mut Hall {
    let refuse = |msg: &str| {
        log(LOG_ERROR, format!("hall: {msg}"));
        write_err(err, err_len, msg);
        std::ptr::null_mut()
    };
    let Some(server) = text_of(server) else { return refuse("invalid-options: the server is required") };
    let url = match signaling_url(&server) {
        Ok(url) => url,
        Err(f) => return refuse(&format!("{}: {}", f.code, f.message)),
    };
    let base = text_of(hall_code).filter(|c| !c.is_empty()).unwrap_or_else(|| LOBBY_CODE.to_string());
    if !valid_code(&base) || base.len() > 62 {
        return refuse("invalid-options: a lobby's code is 4-62 characters of A-Z a-z 0-9 _ -");
    }
    let origin = text_of(origin).unwrap_or_else(|| default_origin(&url));
    let entry = Entry {
        row: Row { url, origin, base: base.clone() },
        name: text_of(name).unwrap_or_default(),
        tag: text_of(game_tag).unwrap_or_default(),
    };
    let shared = Arc::new(Shared {
        t0: Instant::now(),
        board: Mutex::new(Board {
            inside: false,
            others: 0,
            name: String::new(),
            lines: VecDeque::new(),
            room: None,
            rooms: VecDeque::new(),
            asking: false,
            mine: Bucket::new(RATE_BURST, 0.0),
        }),
    });
    let (ready_tx, ready_rx) = std::sync::mpsc::channel();
    let (done_tx, done_rx) = std::sync::mpsc::channel();
    let (cmd_tx, cmd_rx) = mpsc::unbounded_channel();
    let thread_shared = shared.clone();
    let spawned = std::thread::Builder::new().name("wclobby-hall".into()).spawn(move || {
        match tokio::runtime::Builder::new_multi_thread().worker_threads(2).thread_name("wclobby-hall-rt").enable_all().build() {
            Ok(rt) => rt.block_on(run(thread_shared, entry, ready_tx, cmd_rx)),
            Err(e) => {
                let _ = ready_tx.send(Err(format!("runtime: {e}")));
            }
        }
        let _ = done_tx.send(());
    });
    if let Err(e) = spawned {
        return refuse(&format!("cannot start the hall's thread: {e}"));
    }
    log(LOG_INFO, format!("hall: entering {base} at {server}"));
    match ready_rx.recv() {
        Ok(Ok(())) => Box::into_raw(Box::new(Hall { shared, cmd_tx, done_rx })),
        Ok(Err(e)) => refuse(&format!("entering the lobby failed: {e}")),
        Err(_) => refuse("the hall's thread ended before entering"),
    }
}

/// # Safety
/// `h` must come from wclobby_hall_enter (or be NULL) and is not used afterwards.
#[no_mangle]
pub unsafe extern "C" fn wclobby_hall_leave(h: *mut Hall) {
    if h.is_null() {
        return;
    }
    let hall = Box::from_raw(h);
    let _ = hall.cmd_tx.send(Cmd::Leave);
    let _ = hall.done_rx.recv_timeout(CLOSE_TIMEOUT + Duration::from_secs(2));
}

/// # Safety
/// `h` must be a live handle; the strings NULL or NUL-terminated.
#[no_mangle]
pub unsafe extern "C" fn wclobby_hall_set_room(h: *mut Hall, code: *const c_char, game: *const c_char, free_seats: c_int) {
    let room = text_of(code).filter(|c| !c.is_empty()).map(|code| OwnRoom {
        code,
        game: text_of(game).unwrap_or_default(),
        free: free_seats.clamp(0, 255),
    });
    (*h).shared.board().room = room;
}

/// # Safety
/// `h` must be a live handle; `text` NULL or NUL-terminated.
#[no_mangle]
pub unsafe extern "C" fn wclobby_hall_say(h: *mut Hall, text: *const c_char) -> c_int {
    let hall = &*h;
    let now = hall.shared.now();
    let line = {
        let mut b = hall.shared.board();
        if !b.inside {
            return SAY_OUT;
        }
        let Ok(line) = check_message(&text_of(text).unwrap_or_default()) else { return SAY_RULES };
        let every = line_every(b.others + 1, false);
        if !b.mine.take(now, every) {
            return SAY_WAIT;
        }
        let echo = format!("{}: {line}", b.name);
        b.line(echo);
        line
    };
    if hall.cmd_tx.send(Cmd::Say(line)).is_err() {
        return SAY_OUT;
    }
    SAY_SENT
}

/// # Safety
/// `h` must be a live handle; `line` NULL or `size` writable bytes.
#[no_mangle]
pub unsafe extern "C" fn wclobby_hall_take_line(h: *mut Hall, line: *mut c_char, size: usize) -> c_int {
    if line.is_null() || size == 0 {
        return 0;
    }
    match (*h).shared.board().lines.pop_front() {
        Some(text) => {
            copy_out(&text, line, size);
            1
        }
        None => 0,
    }
}

/// # Safety
/// `h` must be a live handle.
#[no_mangle]
pub unsafe extern "C" fn wclobby_hall_pilots(h: *mut Hall) -> c_int {
    let b = (*h).shared.board();
    if b.inside { b.others as c_int + 1 } else { 0 }
}

/// # Safety
/// `h` must be a live handle.
#[no_mangle]
pub unsafe extern "C" fn wclobby_hall_ask_rooms(h: *mut Hall) {
    let hall = &*h;
    {
        let mut b = hall.shared.board();
        if !b.inside {
            return;
        }
        if !b.asking {
            b.rooms.clear();
            b.asking = true;
        }
    }
    if hall.cmd_tx.send(Cmd::AskRooms).is_err() {
        hall.shared.board().asking = false;
    }
}

/// # Safety
/// `h` must be a live handle; the buffers NULL or of the sizes given.
#[no_mangle]
pub unsafe extern "C" fn wclobby_hall_take_room(
    h: *mut Hall,
    code: *mut c_char,
    code_size: usize,
    game: *mut c_char,
    game_size: usize,
    free_seats: *mut c_int,
) -> c_int {
    let mut b = (*h).shared.board();
    match b.rooms.pop_front() {
        Some((c, g, free)) => {
            copy_out(&c, code, code_size);
            copy_out(&g, game, game_size);
            if !free_seats.is_null() {
                *free_seats = free;
            }
            1
        }
        None if b.asking => 0,
        None => -1,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn signaling_urls() {
        assert_eq!(signaling_url("https://pqrstuvw.xyz/lobbylink").unwrap(), "wss://pqrstuvw.xyz/lobbylink/ws");
        assert_eq!(signaling_url("http://127.0.0.1:8787").unwrap(), "ws://127.0.0.1:8787/ws");
        assert_eq!(signaling_url("wss://h/ws/?x#y").unwrap(), "wss://h/ws");
        assert_eq!(default_origin("wss://pqrstuvw.xyz/lobbylink/ws"), "https://pqrstuvw.xyz");
        assert!(signaling_url("ftp://h").is_err());
    }

    #[test]
    fn direct_ice() {
        let (all, direct) = ice_servers(&json!([{ "urls": ["turn:t.example:3478?transport=udp", "turn:t.example:3478?transport=tcp"], "username": "u", "credential": "c" }]));
        assert_eq!(all.len(), 1);
        assert_eq!(direct.len(), 1);
        assert_eq!(direct[0].urls, vec!["stun:t.example:3478"]);
        let (_, direct) = ice_servers(&json!([{ "urls": "stun:s.example" }, { "urls": "turn:t.example" }]));
        assert_eq!(direct.len(), 1);
        assert_eq!(direct[0].urls, vec!["stun:s.example"]);
    }

    #[test]
    fn server_numbers() {
        assert_eq!(number_after("maxPlayers 32 exceeds limit 16", "exceeds limit "), Some(16));
        assert_eq!(number_after("playerId 40 out of range 0..31", "out of range 0.."), Some(31));
        assert_eq!(number_after("nothing", "exceeds limit "), None);
    }
}
