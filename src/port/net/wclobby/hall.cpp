/* The browser pages' public lobby (dosbox3d's web/hall.js) for a native pilot,
 * as dosbox3d's wclobby/src/hall.rs has it: a seat in WC-LOBBY, WC-LOBBY0, ...,
 * a "hall" data channel to every other pilot there, and the page's JSON on it
 * (hello, chat, and the question for open rooms).  A loop owns the state; the
 * C side reads a board under a mutex and queues commands. */
#include <cmath>
#include <cstring>
#include <deque>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <thread>
#include <vector>

#include "wclobby.h"

#include "chatfilter.h"
#include "log.h"
#include "loop.h"
#include "roots.h"
#include "signaling.h"

namespace wcl {

namespace {

/* hall.js's numbers. */
const uint16_t kSeats = 32;
const size_t kClaimSeats = 256;
const size_t kLobbies = 32;
const size_t kClaimBatch = 32;
const double kOfferSpreadMs = 25;
const double kOfferSpreadMaxMs = 6000;
const uint64_t kClaimAfterMs = 150000;
const double kHeartbeatMs = 25000;
const int kConnectTimeoutMs = 20000;
const double kDirectWaitMs = 12000;
const double kRelayWaitMs = 30000;
const int kMaxAttempts = 3;
const size_t kMaxWire = 600;
const double kReplayAgeMs = 15 * 60000;
const double kReplayEveryMs = 60000;
const double kRoomsWaitMs = 2500;
const double kLinksWaitMs = 8000;
/* Lines kept for the game to read (the page's log keeps as many). */
const size_t kLinesKept = 200;
/* A pilot whose link closed and who is not back within this has left. */
const double kDepartureGraceMs = 20000;
const int kCloseTimeoutMs = 3000;

struct Fail {
    std::string code;
    std::string message;
};

std::string Str(const json &m, const char *key)
{
    return m.is_object() && m.contains(key) && m[key].is_string() ? m[key].get<std::string>() : "";
}

bool IsJoined(const json &m)
{
    return Str(m, "type") == "joined";
}

std::string CodeOf(const json &m)
{
    return Str(m, "code");
}

json RoomFull()
{
    return json{{"type", "error"}, {"code", "room-full"}, {"message", "every seat is taken"}};
}

/* The digits after `after` in a server's message ("exceeds limit 32"). */
std::optional<size_t> NumberAfter(const std::string &message, const std::string &after)
{
    size_t at = message.find(after);
    if (at == std::string::npos)
        return std::nullopt;
    size_t i = at + after.size(), j = i;
    while (j < message.size() && isdigit((unsigned char)message[j]))
        j++;
    if (j == i)
        return std::nullopt;
    return size_t(std::stoull(message.substr(i, j - i)));
}

class Rng {
public:
    Rng()
    {
        uint64_t t = uint64_t(std::chrono::system_clock::now().time_since_epoch().count());
        uint64_t here = uint64_t(reinterpret_cast<uintptr_t>(&t));
        mState = t ^ ((here << 32) | (here >> 32)) ^ uint64_t(std::hash<std::thread::id>()(std::this_thread::get_id()));
    }
    uint64_t Next()
    {
        mState += 0x9e3779b97f4a7c15ull;
        uint64_t z = mState;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return z ^ (z >> 31);
    }
    double Unit() { return double(Next() >> 11) / double(1ull << 53); }
    std::vector<size_t> Shuffled(size_t n)
    {
        std::vector<size_t> a(n);
        for (size_t i = 0; i < n; i++)
            a[i] = i;
        for (size_t i = n; i-- > 1;)
            std::swap(a[i], a[size_t(Next() % (i + 1))]);
        return a;
    }
    /* Math.random().toString(36).slice(2, 10) */
    std::string Word()
    {
        std::string w;
        for (int i = 0; i < 8; i++)
            w.push_back("0123456789abcdefghijklmnopqrstuvwxyz"[Next() % 36]);
        return w;
    }

private:
    uint64_t mState;
};

/* The signalling WebSocket: messages wait in an inbox until a handler is set. */
class Socket : public std::enable_shared_from_this<Socket> {
public:
    static std::shared_ptr<Socket> Open(const std::string &url, const std::string &origin, Fail &fail)
    {
        auto s = std::shared_ptr<Socket>(new Socket());
        rtc::WebSocketConfiguration config;
        config.caCertificatePemFile = RootCertificates();
        s->mWs = std::make_shared<rtc::WebSocket>(config);
        std::weak_ptr<Socket> weak = s;
        s->mWs->onOpen([weak] {
            if (auto self = weak.lock()) {
                std::lock_guard<std::mutex> lock(self->mMutex);
                self->mOpen = true;
                self->mCv.notify_all();
            }
        });
        s->mWs->onError([weak](std::string error) {
            if (auto self = weak.lock()) {
                std::lock_guard<std::mutex> lock(self->mMutex);
                if (self->mError.empty())
                    self->mError = error;
                self->mCv.notify_all();
            }
        });
        s->mWs->onClosed([weak] {
            if (auto self = weak.lock())
                self->Ended();
        });
        s->mWs->onMessage([weak](rtc::message_variant data) {
            if (!std::holds_alternative<std::string>(data))
                return;
            if (auto self = weak.lock())
                self->Arrived(std::get<std::string>(std::move(data)));
        });
        try {
            rtc::WebSocket::Headers headers;
            if (!origin.empty())
                headers.emplace("Origin", origin);
            s->mWs->open(url, headers);
        } catch (const std::exception &e) {
            fail = {"connection-failed", std::string("no connection to the lobby server: ") + e.what()};
            return nullptr;
        }
        std::unique_lock<std::mutex> lock(s->mMutex);
        bool settled = s->mCv.wait_for(lock, std::chrono::milliseconds(kConnectTimeoutMs),
                                       [&] { return s->mOpen || s->mEnded || !s->mError.empty(); });
        if (s->mOpen)
            return s;
        lock.unlock();
        s->Close();
        fail = settled ? Fail{"connection-failed", "no connection to the lobby server: " +
                                                       (s->mError.empty() ? std::string("closed") : s->mError)}
                       : Fail{"connect-timeout", "the lobby server did not answer"};
        return nullptr;
    }

    bool Send(const std::string &text)
    {
        try {
            return mWs->send(text);
        } catch (const std::exception &) {
            return false;
        }
    }

    /* Before a handler: the next message by the deadline. */
    bool Next(std::string &text, double deadline, bool &timedOut)
    {
        std::unique_lock<std::mutex> lock(mMutex);
        auto left = std::chrono::milliseconds(int64_t(std::max(0.0, deadline - NowMs())));
        timedOut = !mCv.wait_for(lock, left, [&] { return !mInbox.empty() || mEnded; });
        if (mInbox.empty())
            return false;
        text = std::move(mInbox.front());
        mInbox.pop_front();
        return true;
    }

    void SetHandler(std::function<void(std::string)> onText, std::function<void()> onClosed)
    {
        bool ended = false;
        {
            /* (Under the lock the callbacks take, so nothing overtakes these.) */
            std::lock_guard<std::mutex> lock(mMutex);
            for (auto &text : mInbox)
                onText(std::move(text));
            mInbox.clear();
            mOnText = std::move(onText);
            mOnClosed = std::move(onClosed);
            if (mEnded && !mEndTold)
                ended = mEndTold = true;
        }
        if (ended)
            mOnClosed();
    }

    void Close()
    {
        try {
            mWs->close();
        } catch (const std::exception &) {
        }
    }

    ~Socket()
    {
        mWs->resetCallbacks();
        Close();
    }

private:
    Socket() = default;
    void Arrived(std::string text)
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mOnText)
            mOnText(std::move(text));
        else {
            mInbox.push_back(std::move(text));
            mCv.notify_all();
        }
    }
    void Ended()
    {
        std::function<void()> onClosed;
        {
            std::lock_guard<std::mutex> lock(mMutex);
            mEnded = true;
            if (mOnClosed && !mEndTold) {
                mEndTold = true;
                onClosed = mOnClosed;
            }
            mCv.notify_all();
        }
        if (onClosed)
            onClosed();
    }

    std::shared_ptr<rtc::WebSocket> mWs;
    std::mutex mMutex;
    std::condition_variable mCv;
    std::deque<std::string> mInbox;
    bool mOpen = false;
    bool mEnded = false;
    bool mEndTold = false;
    std::string mError;
    std::function<void(std::string)> mOnText;
    std::function<void()> mOnClosed;
};

struct Row {
    std::string url;
    std::string origin;
    std::string base;
};

struct Seat {
    std::shared_ptr<Socket> socket;
    json joined;
    uint16_t seats = kSeats;
};

/* The server answers every question with "joined" or an error, in order, so
 * several go at once; after a "joined" the rest are "already-joined". */
class Asker {
public:
    Asker(std::shared_ptr<Socket> socket, uint16_t seats) : mSocket(std::move(socket)), mSeats(seats) {}

    bool AskAll(const std::vector<json> &messages, std::vector<json> &got, Fail &fail)
    {
        for (const auto &m : messages)
            if (!mSocket->Send(m.dump())) {
                fail = {"connection-failed", "no connection to the lobby server"};
                return false;
            }
        double deadline = NowMs() + kConnectTimeoutMs;
        got.clear();
        for (;;) {
            std::string text;
            bool timedOut = false;
            if (!mSocket->Next(text, deadline, timedOut)) {
                fail = timedOut ? Fail{"connect-timeout", "the lobby server did not answer"}
                                : Fail{"connection-closed", "the lobby server closed the connection"};
                return false;
            }
            json m = json::parse(text, nullptr, false);
            std::string type = Str(m, "type");
            if (type != "joined" && type != "error")
                continue;
            bool joined = IsJoined(m);
            got.push_back(std::move(m));
            if (joined || got.size() == messages.size())
                return true;
        }
    }
    bool Ask(const json &m, json &answer, Fail &fail)
    {
        std::vector<json> got;
        if (!AskAll({m}, got, fail))
            return false;
        answer = got.empty() ? json() : got.back();
        return true;
    }
    bool Join(const std::string &code, const std::string &token, json &answer, Fail &fail)
    {
        json m = {{"type", "join"},
                  {"code", code},
                  {"create",
                   {{"maxPlayers", mSeats},
                    {"waitUntilFull", false},
                    {"allowLateJoin", true},
                    {"allowReconnect", true},
                    {"allowReplacement", true},
                    {"reconnectPolicy", "token-or-claim-after-timeout"},
                    {"claimAfterMs", kClaimAfterMs}}}};
        if (!token.empty())
            m["resumeToken"] = token;
        return Ask(m, answer, fail);
    }
    /* A full lobby: the seat of a pilot silent too long, if there is one
     * (asked for a batch at a time, in no order). */
    bool Claim(const std::string &code, json &answer, Fail &fail)
    {
        size_t seats = kClaimSeats;
        std::vector<size_t> ids = mRng.Shuffled(kClaimSeats);
        for (size_t at = 0; at < ids.size(); at += kClaimBatch) {
            std::vector<json> messages;
            for (size_t i = at; i < std::min(at + kClaimBatch, ids.size()); i++)
                if (ids[i] < seats)
                    messages.push_back({{"type", "claim-slot"}, {"code", code}, {"playerId", ids[i]}});
            if (messages.empty())
                continue;
            std::vector<json> answers;
            if (!AskAll(messages, answers, fail))
                return false;
            for (const auto &m : answers)
                if (IsJoined(m)) {
                    answer = m;
                    return true;
                }
            for (const auto &m : answers) {
                std::string message = Str(m, "message");
                std::string c = CodeOf(m);
                auto range = NumberAfter(message, "out of range 0..");
                if (c == "invalid-target" && range)
                    seats = std::min(seats, *range + 1);
                else if (c == "room-not-found")
                    return Join(code, "", answer, fail);
                else if (c != "slot-not-claimable") {
                    answer = RoomFull();
                    return true;
                }
            }
        }
        answer = RoomFull();
        return true;
    }
    bool SeatIn(const std::string &code, const std::string &token, json &r, Fail &fail)
    {
        if (!Join(code, token, r, fail))
            return false;
        /* (A server set up with fewer seats to a room says how many.) */
        if (CodeOf(r) == "invalid-create") {
            auto limit = NumberAfter(Str(r, "message"), "exceeds limit ");
            if (limit && *limit >= 2) {
                mSeats = uint16_t(std::min<size_t>(*limit, 65535));
                if (!Join(code, token, r, fail))
                    return false;
            }
        }
        if (!IsJoined(r) && CodeOf(r) == "room-full")
            return Claim(code, r, fail);
        return true;
    }
    uint16_t Seats() const { return mSeats; }

private:
    std::shared_ptr<Socket> mSocket;
    uint16_t mSeats;
    Rng mRng;
};

/* The seat this pilot had (its token) while it may still be its own, or one
 * in the first lobby of the row that has one. */
bool TakeSeat(const Row &row, const std::string &code, const std::string &token, uint16_t seats, Seat &seat,
              Fail &fail)
{
    auto socket = Socket::Open(row.url, row.origin, fail);
    if (!socket)
        return false;
    Asker asker(socket, seats);
    json r = RoomFull();
    if (!token.empty() && !asker.SeatIn(code, token, r, fail))
        return false;
    for (size_t n = 0; n < kLobbies && !IsJoined(r) && CodeOf(r) == "room-full"; n++)
        if (!asker.SeatIn(LobbyCode(n, row.base), "", r, fail))
            return false;
    if (!IsJoined(r)) {
        std::string c = CodeOf(r);
        std::string message = Str(r, "message");
        fail = {c.empty() ? "error" : c,
                c == "room-full" ? "every lobby is full" : message.empty() ? "the lobby server refused" : message};
        return false;
    }
    seat = {socket, r, asker.Seats()};
    return true;
}

struct Slot {
    bool occupied = false;
    bool connected = false;
};

std::vector<Slot> Slots(size_t count, const json &players)
{
    std::vector<Slot> out(count);
    if (!players.is_array())
        return out;
    for (const auto &p : players) {
        if (!p.is_object() || !p.contains("id") || !p["id"].is_number_unsigned())
            continue;
        size_t id = p["id"].get<size_t>();
        if (id < count)
            out[id] = {Truthy(p.value("occupied", json())), Truthy(p.value("connected", json()))};
    }
    return out;
}

struct OwnRoom {
    std::string code;
    std::string game;
    int free = 0;
};

struct OpenRoom {
    std::string code;
    std::string game;
    int free = 0;
};

/* What the C side sees. */
struct Board {
    /* In the lobby (also while the seat is being taken again). */
    bool inside = false;
    /* Pilots linked to this one. */
    size_t others = 0;
    /* The callsign shown. */
    std::string name;
    std::deque<std::string> lines;
    std::optional<OwnRoom> room;
    std::deque<OpenRoom> rooms;
    /* A question for open rooms is out. */
    bool asking = false;
    /* What this pilot may still say. */
    Bucket mine{kRateBurst, 0};

    void Line(std::string text)
    {
        if (lines.size() >= kLinesKept)
            lines.pop_front();
        lines.push_back(std::move(text));
    }
};

struct Link {
    uint64_t epoch = 0;
    std::shared_ptr<rtc::PeerConnection> pc;
    std::shared_ptr<rtc::DataChannel> dc;
    bool initiator = false;
    int attempt = 0;
    bool open = false;
    uint64_t timer = 0;
    /* Candidates that came before the remote description; none once it is set. */
    std::optional<std::vector<json>> pending{std::vector<json>()};
};

/* A pilot the game was told of, and since when its link is closed. */
struct Known {
    std::string name;
    std::optional<double> goneAt;
};

struct Ask {
    std::string n;
    size_t asked = 0;
    std::set<uint16_t> answered;
    std::set<std::string> codes;
    double requested = 0;
    std::optional<double> sent;
};

} // namespace

class Hall : public std::enable_shared_from_this<Hall> {
public:
    static std::shared_ptr<Hall> Enter(Row row, const std::string &name, const std::string &tag, std::string &error);

    std::mutex mBoardMutex;
    Board mBoard;

    void Say(std::string line)
    {
        Post([line](Hall &h) {
            h.mLastLine = std::make_pair(line, NowMs());
            h.Broadcast(json{{"t", "chat"}, {"text", line}}.dump());
        });
    }
    void AskRooms()
    {
        Post([](Hall &h) {
            h.StartAsk();
            h.AskProgress();
        });
    }
    void Leave();

private:
    Hall() = default;
    void Post(std::function<void(Hall &)> task);
    void After(double ms, std::function<void(Hall &)> task, uint64_t *id = nullptr);

    std::string Fallback(uint16_t id) const { return "Pilot " + std::to_string(id + 1); }
    std::string MyName() const { return mNameOk ? mName : Fallback(mSelfId); }
    std::string MyTag() const { return IsGameTag(mTag) ? mTag : ""; }
    Slot SlotOf(uint16_t id) const { return id < mPlayers.size() ? mPlayers[id] : Slot(); }
    bool IsOpen(uint16_t id) const
    {
        auto it = mLinks.find(id);
        return it != mLinks.end() && it->second.open;
    }
    std::vector<uint16_t> Others() const;
    size_t There() const;
    double Every(bool receiving) const { return LineEvery(Others().size() + 1, receiving); }
    void Publish();
    void Line(const std::string &text);
    bool IsLobby(const std::string &code) const
    {
        return IsLobbyCode(code, mRow.base) || IsLobbyCode(code, kLobbyCode);
    }
    void WsSend(const std::string &text);
    void Signal(uint16_t to, json payload);
    bool Send(uint16_t id, const std::string &text);
    void Broadcast(const std::string &text);

    void Adopt(Seat seat);
    void OfferSoon(uint16_t id);
    void ForgetOffers();
    void Lost(const std::string &code, const std::string &message);
    void SeatLost(const std::string &code);
    void Reconnect();
    void Rejoined(bool ok, Seat seat, Fail fail);
    void GoOut(const std::string &why);
    void ServerSays(const json &m);
    void PeerCame(uint16_t id, bool fresh);
    bool MakeLink(uint16_t id, bool initiator, bool relay);
    Link *Current(uint16_t id, uint64_t epoch);
    void DropLink(uint16_t id);
    void Offer(uint16_t id, int attempt);
    void LinkFailed(uint16_t id, uint64_t epoch);
    void SignalFrom(uint16_t from, const json &payload);
    void Flush(uint16_t id);
    void Hello(std::optional<uint16_t> to, bool reply);
    void LinkOpened(uint16_t id);
    void LinkClosed(uint16_t id);
    void Arrived(uint16_t id, const std::string &name, const std::string &tag);
    void Departed(uint16_t id);
    void FromPilot(uint16_t id, const std::string &raw);
    void RoomAnswer(uint16_t id, const json &a);
    void StartAsk();
    void AskProgress();
    void FinishAsk();
    void EachSecond();
    void Heartbeat();
    void Shutdown();

    Row mRow;
    std::string mCode;
    uint16_t mSeats = kSeats;
    std::string mName;
    bool mNameOk = false;
    std::string mTag;
    uint16_t mSelfId = 0;
    std::vector<Slot> mPlayers;
    std::string mToken;
    json mIceList = json::array();
    std::shared_ptr<Socket> mWs;
    /* The socket's number: what an older socket says is not heard. */
    uint64_t mConn = 0;
    bool mConnecting = false;
    std::map<uint16_t, Link> mLinks;
    uint64_t mEpochs = 0;
    std::map<uint16_t, std::pair<uint64_t, uint64_t>> mSoon;
    uint64_t mSoonTokens = 0;
    /* The callsigns from the pilots' hellos. */
    std::map<uint16_t, std::string> mPilots;
    std::map<uint16_t, Known> mKnown;
    std::map<uint16_t, Bucket> mBuckets;
    std::map<uint16_t, Bucket> mHellos;
    std::map<uint16_t, double> mReplays;
    std::map<uint16_t, std::string> mShown;
    std::map<uint16_t, Bucket> mAskers;
    std::optional<Ask> mAsk;
    std::optional<std::pair<std::string, double>> mLastLine;
    int mRetries = 0;
    bool mOut = false;
    Rng mRng;

    std::mutex mDoneMutex;
    std::condition_variable mDoneCv;
    bool mDone = false;

    /* Last: it stops first. */
    Loop mLoop;
};

void Hall::Post(std::function<void(Hall &)> task)
{
    std::weak_ptr<Hall> weak = weak_from_this();
    mLoop.Post([weak, task]() {
        if (auto hall = weak.lock())
            task(*hall);
    });
}

void Hall::After(double ms, std::function<void(Hall &)> task, uint64_t *id)
{
    std::weak_ptr<Hall> weak = weak_from_this();
    uint64_t timer = mLoop.After(ms, [weak, task]() {
        if (auto hall = weak.lock())
            task(*hall);
    });
    if (id)
        *id = timer;
}

std::vector<uint16_t> Hall::Others() const
{
    std::vector<uint16_t> out;
    for (uint16_t id = 0; id < mPlayers.size(); id++)
        if (id != mSelfId && SlotOf(id).occupied && IsOpen(id))
            out.push_back(id);
    return out;
}

size_t Hall::There() const
{
    size_t n = 0;
    for (uint16_t id = 0; id < mPlayers.size(); id++)
        if (id != mSelfId && SlotOf(id).occupied && SlotOf(id).connected)
            n++;
    return n;
}

void Hall::Publish()
{
    size_t others = Others().size();
    std::lock_guard<std::mutex> lock(mBoardMutex);
    mBoard.others = others;
}

void Hall::Line(const std::string &text)
{
    Log(LOG_EVENT, "hall: " + text);
    std::lock_guard<std::mutex> lock(mBoardMutex);
    mBoard.Line(text);
}

void Hall::WsSend(const std::string &text)
{
    /* (A dead socket's end comes from its callbacks.) */
    if (mWs)
        mWs->Send(text);
}

void Hall::Signal(uint16_t to, json payload)
{
    WsSend(json{{"type", "signal"}, {"to", to}, {"payload", std::move(payload)}}.dump());
}

bool Hall::Send(uint16_t id, const std::string &text)
{
    auto it = mLinks.find(id);
    if (it == mLinks.end() || !it->second.open)
        return false;
    try {
        return it->second.dc->send(text);
    } catch (const std::exception &) {
        return false;
    }
}

void Hall::Broadcast(const std::string &text)
{
    for (uint16_t id = 0; id < mPlayers.size(); id++)
        if (id != mSelfId)
            Send(id, text);
}

/* -- the seat ----------------------------------------------------------------- */

void Hall::Adopt(Seat seat)
{
    const json &j = seat.joined;
    mSeats = seat.seats;
    if (!CodeOf(j).empty())
        mCode = CodeOf(j);
    mSelfId = uint16_t(j.value("selfId", 0));
    size_t max = j.value("maxPlayers", 0);
    mToken = Str(j, "resumeToken");
    mPlayers = Slots(max, j.contains("players") ? j["players"] : json());
    mIceList = j.contains("iceServers") ? j["iceServers"] : json::array();
    uint64_t conn = ++mConn;
    mWs = seat.socket;
    std::weak_ptr<Hall> weak = shared_from_this();
    mWs->SetHandler(
        [weak, conn](std::string text) {
            if (auto hall = weak.lock())
                hall->Post([conn, text](Hall &h) {
                    if (conn != h.mConn)
                        return;
                    json m = json::parse(text, nullptr, false);
                    if (!m.is_discarded())
                        h.ServerSays(m);
                });
        },
        [weak, conn]() {
            if (auto hall = weak.lock())
                hall->Post([conn](Hall &h) {
                    if (conn == h.mConn && h.mWs)
                        h.Lost("connection-lost", "the connection to the lobby server was lost");
                });
        });
    /* The lower seat offers: to everybody above who is there now; those
     * below offer to us when the server tells them we came. */
    std::vector<uint16_t> ids;
    for (auto &entry : mLinks)
        ids.push_back(entry.first);
    for (auto id : ids)
        DropLink(id);
    for (uint16_t id = 0; id < mPlayers.size(); id++)
        if (id > mSelfId && SlotOf(id).occupied && SlotOf(id).connected)
            OfferSoon(id);
    {
        std::lock_guard<std::mutex> lock(mBoardMutex);
        mBoard.inside = true;
        mBoard.name = MyName();
    }
    Publish();
    Log(LOG_INFO, "hall: in " + mCode + " as pilot " + std::to_string(mSelfId + 1) + " of " + std::to_string(max));
}

void Hall::OfferSoon(uint16_t id)
{
    auto it = mSoon.find(id);
    if (it != mSoon.end()) {
        mLoop.Cancel(it->second.second);
        mSoon.erase(it);
    }
    double crowd = 0;
    for (const auto &p : mPlayers)
        crowd += p.occupied ? 1 : 0;
    double ms = mRng.Unit() * std::min(kOfferSpreadMaxMs, kOfferSpreadMs * crowd);
    uint64_t token = ++mSoonTokens;
    uint64_t timer = 0;
    After(
        ms,
        [id, token](Hall &h) {
            auto soon = h.mSoon.find(id);
            if (soon == h.mSoon.end() || soon->second.first != token)
                return;
            h.mSoon.erase(soon);
            Slot s = h.SlotOf(id);
            if (!h.mOut && h.mWs && s.occupied && s.connected && !h.mLinks.count(id))
                h.Offer(id, 0);
        },
        &timer);
    mSoon[id] = {token, timer};
}

void Hall::ForgetOffers()
{
    for (auto &entry : mSoon)
        mLoop.Cancel(entry.second.second);
    mSoon.clear();
}

/* The seat is gone, or the socket is: the links to the others stay up unless
 * the server ended the room or gave the seat away. */
void Hall::Lost(const std::string &code, const std::string &message)
{
    bool gone = code == "replaced" || code == "session-superseded" || code == "room-expired";
    if (mWs) {
        mWs->Close();
        mWs.reset();
    }
    mConn++;
    ForgetOffers();
    if (gone) {
        mToken.clear();
        std::vector<uint16_t> ids;
        for (auto &entry : mLinks)
            ids.push_back(entry.first);
        for (auto id : ids)
            DropLink(id);
        Publish();
    }
    Log(LOG_INFO, "hall: " + code + ": " + message);
    if (code == "session-superseded") {
        GoOut("The lobby is open elsewhere with this seat: left it here.");
        return;
    }
    SeatLost(code);
}

/* Take a seat again, soon and then less and less often. */
void Hall::SeatLost(const std::string &code)
{
    double delay = code == "room-expired"
                       ? 500.0 + mRng.Unit() * 2500.0
                       : std::min(30000.0, 2000.0 * std::pow(2.0, std::min(mRetries, 8))) * (0.7 + 0.6 * mRng.Unit());
    mRetries++;
    After(delay, [](Hall &h) { h.Reconnect(); });
}

void Hall::Reconnect()
{
    if (mOut || mConnecting || mWs)
        return;
    mConnecting = true;
    std::weak_ptr<Hall> weak = shared_from_this();
    Row row = mRow;
    std::string code = mCode, token = mToken;
    uint16_t seats = mSeats;
    std::thread([weak, row, code, token, seats]() {
        Seat seat;
        Fail fail;
        bool ok = TakeSeat(row, code, token, seats, seat, fail);
        if (auto hall = weak.lock())
            hall->Post([ok, seat, fail](Hall &h) { h.Rejoined(ok, seat, fail); });
    }).detach();
}

void Hall::Rejoined(bool ok, Seat seat, Fail fail)
{
    mConnecting = false;
    if (ok) {
        if (!mOut) {
            Adopt(std::move(seat));
            mRetries = 0;
        }
    } else if (fail.code == "room-full")
        GoOut("Every lobby is full: left the lobby.");
    else {
        Log(LOG_INFO, "hall: " + fail.code + ": " + fail.message);
        SeatLost(fail.code);
    }
}

void Hall::GoOut(const std::string &why)
{
    mOut = true;
    Line(why);
    {
        std::lock_guard<std::mutex> lock(mBoardMutex);
        mBoard.inside = false;
    }
    Shutdown();
}

void Hall::ServerSays(const json &m)
{
    std::string type = Str(m, "type");
    std::optional<uint16_t> id;
    if (m.contains("playerId") && m["playerId"].is_number_unsigned())
        id = m["playerId"].get<uint16_t>();
    if (type == "player-joined") {
        if (m.contains("players") && m["players"].is_array())
            mPlayers = Slots(mPlayers.size(), m["players"]);
        if (id)
            PeerCame(*id, true);
    } else if (type == "player-rejoined" || type == "player-replaced") {
        if (!id)
            return;
        if (*id < mPlayers.size())
            mPlayers[*id] = {true, true};
        PeerCame(*id, type == "player-replaced");
    } else if (type == "player-left") {
        if (!id)
            return;
        bool explicitLeave = Str(m, "reason") == "explicit-leave";
        if (*id < mPlayers.size()) {
            mPlayers[*id].connected = false;
            if (explicitLeave)
                mPlayers[*id].occupied = false;
        }
        /* (Only its socket to the server may be gone: an open channel stays.) */
        if (explicitLeave) {
            auto soon = mSoon.find(*id);
            if (soon != mSoon.end()) {
                mLoop.Cancel(soon->second.second);
                mSoon.erase(soon);
            }
            DropLink(*id);
            Departed(*id);
        }
        Publish();
    } else if (type == "signal") {
        if (m.contains("from") && m["from"].is_number_unsigned() && m.contains("payload"))
            SignalFrom(m["from"].get<uint16_t>(), m["payload"]);
    } else if (type == "error") {
        std::string code = Str(m, "code");
        std::string message = Str(m, "message");
        if (message.empty())
            message = code;
        /* (the answer to our sign of life, and to the seats asked for after
         * the one we got) */
        if (code == "invalid-message" || code == "already-joined")
            return;
        if (code == "replaced" || code == "session-superseded" || code == "room-expired" || code == "slow-consumer")
            Lost(code, message);
        else
            Log(LOG_EVENT, "hall: the server says " + code + ": " + message);
    }
}

/* fresh: another pilot took the seat. */
void Hall::PeerCame(uint16_t id, bool fresh)
{
    if (id == mSelfId)
        return;
    if (fresh)
        Departed(id);
    DropLink(id);
    Publish();
    if (mSelfId < id)
        OfferSoon(id);
}

/* -- links -------------------------------------------------------------------- */

bool Hall::MakeLink(uint16_t id, bool initiator, bool relay)
{
    DropLink(id);
    uint64_t epoch = ++mEpochs;
    rtc::Configuration config;
    config.iceServers = relay ? IceServers(mIceList) : DirectIceServers(mIceList);
    config.disableAutoNegotiation = true;
    Link link;
    try {
        link.pc = std::make_shared<rtc::PeerConnection>(config);
        rtc::DataChannelInit init;
        init.negotiated = true;
        init.id = 1;
        link.dc = link.pc->createDataChannel("hall", init);
    } catch (const std::exception &e) {
        Log(LOG_ERROR, "hall: no link to pilot " + std::to_string(id + 1) + ": " + e.what());
        return false;
    }
    link.epoch = epoch;
    link.initiator = initiator;
    std::weak_ptr<Hall> weak = shared_from_this();
    auto post = [weak](std::function<void(Hall &)> task) {
        if (auto hall = weak.lock())
            hall->Post(std::move(task));
    };
    link.pc->onLocalDescription([post, id, epoch](rtc::Description d) {
        std::string kind = d.typeString();
        std::string sdp = std::string(d);
        post([id, epoch, kind, sdp](Hall &h) {
            Link *l = h.Current(id, epoch);
            if (!l)
                return;
            json payload = {{"kind", kind}, {"sdp", sdp}};
            if (kind == "offer")
                payload["relay"] = l->attempt > 0;
            h.Signal(id, payload);
        });
    });
    link.pc->onLocalCandidate([post, id, epoch](rtc::Candidate c) {
        json candidate = CandidateJson(c);
        post([id, epoch, candidate](Hall &h) {
            if (h.Current(id, epoch))
                h.Signal(id, json{{"kind", "ice"}, {"candidate", candidate}});
        });
    });
    link.pc->onStateChange([post, id, epoch](rtc::PeerConnection::State state) {
        if (state == rtc::PeerConnection::State::Failed)
            post([id, epoch](Hall &h) {
                if (h.Current(id, epoch))
                    h.LinkFailed(id, epoch);
            });
    });
    link.dc->onOpen([post, id, epoch]() {
        post([id, epoch](Hall &h) {
            Link *l = h.Current(id, epoch);
            if (!l)
                return;
            l->open = true;
            if (l->timer) {
                h.mLoop.Cancel(l->timer);
                l->timer = 0;
            }
            h.LinkOpened(id);
        });
    });
    link.dc->onClosed([post, id, epoch]() {
        post([id, epoch](Hall &h) {
            Link *l = h.Current(id, epoch);
            if (!l)
                return;
            bool was = l->open;
            l->open = false;
            if (was)
                h.LinkClosed(id);
        });
    });
    /* (The page's messages are text; anything else is not one.) */
    link.dc->onMessage([](rtc::binary) {},
                       [post, id, epoch](rtc::string text) {
                           post([id, epoch, text](Hall &h) {
                               if (h.Current(id, epoch))
                                   h.FromPilot(id, text);
                           });
                       });
    mLinks[id] = std::move(link);
    return true;
}

Link *Hall::Current(uint16_t id, uint64_t epoch)
{
    auto it = mLinks.find(id);
    return it != mLinks.end() && it->second.epoch == epoch ? &it->second : nullptr;
}

void Hall::DropLink(uint16_t id)
{
    auto it = mLinks.find(id);
    if (it == mLinks.end())
        return;
    Link link = std::move(it->second);
    mLinks.erase(it);
    if (link.timer)
        mLoop.Cancel(link.timer);
    link.dc->resetCallbacks();
    link.pc->resetCallbacks();
    try {
        link.dc->close();
        link.pc->close();
    } catch (const std::exception &) {
    }
    if (link.open)
        LinkClosed(id);
}

void Hall::Offer(uint16_t id, int attempt)
{
    if (mOut || !MakeLink(id, true, attempt > 0))
        return;
    uint64_t epoch = mEpochs;
    Link &link = mLinks[id];
    link.attempt = attempt;
    After(
        attempt > 0 ? kRelayWaitMs : kDirectWaitMs,
        [id, epoch](Hall &h) {
            if (h.Current(id, epoch) && !h.IsOpen(id))
                h.LinkFailed(id, epoch);
        },
        &link.timer);
    try {
        link.pc->setLocalDescription(rtc::Description::Type::Offer);
    } catch (const std::exception &e) {
        Log(LOG_ERROR, "hall: no offer to pilot " + std::to_string(id + 1) + ": " + e.what());
    }
}

/* The offering side tries again, the next time with the relay. */
void Hall::LinkFailed(uint16_t id, uint64_t epoch)
{
    Link *link = Current(id, epoch);
    if (!link || mOut)
        return;
    int next = link->attempt + 1;
    bool offers = link->initiator;
    Log(LOG_EVENT, "hall: the link to pilot " + std::to_string(id + 1) + " failed (attempt " +
                       std::to_string(link->attempt + 1) + ")");
    DropLink(id);
    Publish();
    if (offers && next < kMaxAttempts)
        After(500.0 * next, [id, next](Hall &h) {
            Slot s = h.SlotOf(id);
            if (!h.mOut && h.mWs && !h.mLinks.count(id) && s.occupied && s.connected)
                h.Offer(id, next);
        });
}

void Hall::SignalFrom(uint16_t from, const json &payload)
{
    if (mOut || from == mSelfId)
        return;
    std::string kind = Str(payload, "kind");
    try {
        if (kind == "offer") {
            if (mSelfId < from)
                return; /* (we offer to those above us) */
            if (!MakeLink(from, false, Truthy(payload.value("relay", json()))))
                return;
            Link &link = mLinks[from];
            link.pc->setRemoteDescription(rtc::Description(Str(payload, "sdp"), "offer"));
            Flush(from);
            link.pc->setLocalDescription(rtc::Description::Type::Answer);
        } else if (kind == "answer") {
            auto it = mLinks.find(from);
            if (it == mLinks.end() ||
                it->second.pc->signalingState() != rtc::PeerConnection::SignalingState::HaveLocalOffer)
                return;
            it->second.pc->setRemoteDescription(rtc::Description(Str(payload, "sdp"), "answer"));
            Flush(from);
        } else if (kind == "ice") {
            auto it = mLinks.find(from);
            if (it == mLinks.end())
                return;
            json candidate = payload.contains("candidate") ? payload["candidate"] : json();
            if (it->second.pending)
                it->second.pending->push_back(candidate);
            else if (candidate.is_object())
                AddCandidate(*it->second.pc, candidate);
        }
    } catch (const std::exception &e) {
        Log(LOG_ERROR, "hall: connecting to pilot " + std::to_string(from + 1) + ": " + e.what());
    }
}

void Hall::Flush(uint16_t id)
{
    auto it = mLinks.find(id);
    if (it == mLinks.end() || !it->second.pending)
        return;
    std::vector<json> queued = std::move(*it->second.pending);
    it->second.pending.reset();
    for (const auto &c : queued)
        if (c.is_object())
            AddCandidate(*it->second.pc, c);
}

/* -- what goes over the links ---------------------------------------------------- */

void Hall::Hello(std::optional<uint16_t> to, bool reply)
{
    std::string m =
        json{{"t", "hello"}, {"name", MyName()}, {"game", MyTag()}, {"reply", reply}, {"build", "dev"}}.dump();
    if (to)
        Send(*to, m);
    else
        Broadcast(m);
}

void Hall::LinkOpened(uint16_t id)
{
    Log(LOG_EVENT, "hall: linked to pilot " + std::to_string(id + 1));
    Hello(id, false);
    /* (A newcomer is told our last line while it is fresh.) */
    if (mLastLine) {
        double age = NowMs() - mLastLine->second;
        if (age < kReplayAgeMs)
            Send(id, json{{"t", "chat"}, {"text", mLastLine->first}, {"old", uint64_t(std::llround(age))}}.dump());
    }
    Publish();
}

void Hall::LinkClosed(uint16_t id)
{
    Log(LOG_EVENT, "hall: the link to pilot " + std::to_string(id + 1) + " closed");
    mPilots.erase(id);
    auto known = mKnown.find(id);
    if (known != mKnown.end() && !known->second.goneAt)
        known->second.goneAt = NowMs();
    Publish();
}

/* The game is told of a pilot once, and once more when it has gone. */
void Hall::Arrived(uint16_t id, const std::string &name, const std::string &tag)
{
    auto same = mKnown.find(id);
    if (same != mKnown.end() && same->second.name == name) {
        same->second.goneAt.reset();
        return;
    }
    /* (The same pilot in another seat: the lobby was taken again.) */
    std::optional<uint16_t> moved;
    for (auto &entry : mKnown)
        if (entry.first != id && entry.second.name == name && entry.second.goneAt) {
            moved = entry.first;
            break;
        }
    if (moved)
        mKnown.erase(*moved);
    std::string came = tag.empty() ? name + " entered the lobby" : name + " (" + tag + ") entered the lobby";
    auto old = mKnown.find(id);
    std::optional<Known> was;
    if (old != mKnown.end())
        was = old->second;
    mKnown[id] = Known{name, std::nullopt};
    if (was && !was->goneAt)
        Line(was->name + " is " + name + " now");
    else if (was) {
        Line(was->name + " left the lobby");
        if (!moved)
            Line(came);
    } else if (!moved)
        Line(came);
}

void Hall::Departed(uint16_t id)
{
    auto it = mKnown.find(id);
    if (it == mKnown.end())
        return;
    std::string name = it->second.name;
    mKnown.erase(it);
    Line(name + " left the lobby");
}

void Hall::FromPilot(uint16_t id, const std::string &raw)
{
    if (JsLength(raw) > kMaxWire)
        return;
    json m = json::parse(raw, nullptr, false);
    if (m.is_discarded() || !m.is_object())
        return;
    double now = NowMs();
    std::string t = Str(m, "t");
    if (t == "hello") {
        if (!mHellos.emplace(id, Bucket(4.0, now)).first->second.Take(now, 2000.0))
            return;
        std::string name;
        if (CheckName(Str(m, "name"), name) != Refusal::None)
            name = Fallback(id);
        std::string tag = Str(m, "game");
        if (!IsGameTag(tag))
            tag.clear();
        Arrived(id, name, tag);
        mPilots[id] = name;
        if (!Truthy(m.value("reply", json())))
            Hello(id, true);
    } else if (t == "chat") {
        std::string text;
        Refusal why = CheckMessage(Str(m, "text"), text);
        if (why != Refusal::None) {
            Log(LOG_EVENT, "hall: dropped a line from pilot " + std::to_string(id + 1) + " (" + RefusalName(why) + ")");
            return;
        }
        auto pilot = mPilots.find(id);
        std::string who = pilot != mPilots.end() ? pilot->second : Fallback(id);
        if (m.contains("old")) {
            /* A line said before we came: one a minute from a seat, and not
             * the one we have already. */
            double old = Number(m["old"]);
            auto replay = mReplays.find(id);
            bool recent = replay != mReplays.end() && now - replay->second < kReplayEveryMs;
            auto shown = mShown.find(id);
            if (!(old >= 0.0 && old <= kReplayAgeMs) || recent || (shown != mShown.end() && shown->second == text))
                return;
            mReplays[id] = now;
            mShown[id] = text;
            std::string ago =
                old >= 60000.0 ? " (" + std::to_string(int64_t(std::llround(old / 60000.0))) + " min ago)" : "";
            Line(who + ": " + text + ago);
            return;
        }
        double every = Every(true);
        if (!mBuckets.emplace(id, Bucket(kRateBurst, now)).first->second.Take(now, every)) {
            Log(LOG_EVENT, "hall: dropped a line from pilot " + std::to_string(id + 1) + " (too many)");
            return;
        }
        mShown[id] = text;
        Line(who + ": " + text);
    } else if (t == "rooms?") {
        /* A pilot looks for an open game: our room when it has a free seat,
         * or a plain answer. */
        if (!m.contains("n") || !m["n"].is_string() || JsLength(m["n"].get<std::string>()) > 16)
            return;
        if (!mAskers.emplace(id, Bucket(3.0, now)).first->second.Take(now, 5000.0))
            return;
        json answer = {{"t", "room"}, {"n", m["n"]}};
        {
            std::lock_guard<std::mutex> lock(mBoardMutex);
            if (mBoard.room && mBoard.room->free > 0) {
                answer["code"] = mBoard.room->code;
                answer["game"] = mBoard.room->game;
                answer["free"] = mBoard.room->free;
            }
        }
        Send(id, answer.dump());
    } else if (t == "room")
        RoomAnswer(id, m);
}

/* -- "Join open game" ---------------------------------------------------------------- */

void Hall::RoomAnswer(uint16_t id, const json &a)
{
    std::string code = Str(a, "code");
    bool lobby = IsLobby(code);
    if (!mAsk || !mAsk->sent || !a.contains("n") || !a["n"].is_string() || a["n"].get<std::string>() != mAsk->n ||
        !mAsk->answered.insert(id).second)
        return;
    double free = Number(a.contains("free") ? a["free"] : json());
    bool hasGame = a.contains("game") && a["game"].is_string() && JsLength(a["game"].get<std::string>()) <= 16;
    std::string cleaned;
    if (ValidCode(code) && !lobby && CheckMessage(code, cleaned) == Refusal::None && free == std::floor(free) &&
        free >= 1.0 && free <= 255.0 && hasGame && mAsk->codes.insert(code).second) {
        std::lock_guard<std::mutex> lock(mBoardMutex);
        mBoard.rooms.push_back(OpenRoom{code, a["game"].get<std::string>(), int(free)});
    }
    if (mAsk->answered.size() >= mAsk->asked)
        FinishAsk();
}

void Hall::StartAsk()
{
    if (mAsk)
        return; /* (one question at a time) */
    mAsk = Ask();
    mAsk->n = mRng.Word();
    mAsk->requested = NowMs();
    std::lock_guard<std::mutex> lock(mBoardMutex);
    mBoard.asking = true;
}

/* A pilot that has only just entered first gives its links to those already
 * there a few seconds. */
void Hall::AskProgress()
{
    if (!mAsk)
        return;
    double now = NowMs();
    std::vector<uint16_t> others = Others();
    bool ready = others.size() >= There();
    if (!mAsk->sent && (ready || now - mAsk->requested >= kLinksWaitMs)) {
        mAsk->sent = now;
        mAsk->asked = others.size();
        if (others.empty()) {
            FinishAsk();
            return;
        }
        std::string m = json{{"t", "rooms?"}, {"n", mAsk->n}}.dump();
        for (auto id : others)
            Send(id, m);
    } else if (mAsk->sent && now - *mAsk->sent >= kRoomsWaitMs)
        FinishAsk();
}

void Hall::FinishAsk()
{
    if (!mAsk)
        return;
    Log(LOG_INFO, "hall: asked " + std::to_string(mAsk->asked) + " pilots for an open game: " +
                      std::to_string(mAsk->answered.size()) + " answered, " + std::to_string(mAsk->codes.size()) +
                      " with a free seat");
    mAsk.reset();
    std::lock_guard<std::mutex> lock(mBoardMutex);
    mBoard.asking = false;
}

/* -- the loop ---------------------------------------------------------------------- */

void Hall::EachSecond()
{
    if (mOut)
        return;
    double now = NowMs();
    std::vector<uint16_t> gone;
    for (auto &entry : mKnown)
        if (entry.second.goneAt && now - *entry.second.goneAt >= kDepartureGraceMs)
            gone.push_back(entry.first);
    for (auto id : gone)
        Departed(id);
    AskProgress();
    After(1000, [](Hall &h) { h.EachSecond(); });
}

/* (The server counts any message as a sign of life, and answers this one
 * "invalid-message".) */
void Hall::Heartbeat()
{
    if (mOut)
        return;
    WsSend("{\"type\":\"ping\"}");
    After(kHeartbeatMs, [](Hall &h) { h.Heartbeat(); });
}

/* Gives the seat back. */
void Hall::Shutdown()
{
    if (mDone)
        return;
    mOut = true;
    ForgetOffers();
    if (mWs) {
        mWs->Send("{\"type\":\"leave\"}");
        mWs->Close();
        mWs.reset();
    }
    std::vector<uint16_t> ids;
    for (auto &entry : mLinks)
        ids.push_back(entry.first);
    for (auto id : ids) {
        Link &link = mLinks[id];
        link.dc->resetCallbacks();
        link.pc->resetCallbacks();
        try {
            link.dc->close();
            link.pc->close();
        } catch (const std::exception &) {
        }
    }
    mLinks.clear();
    {
        std::lock_guard<std::mutex> lock(mBoardMutex);
        mBoard.inside = false;
        mBoard.others = 0;
        mBoard.asking = false;
    }
    Log(LOG_INFO, "hall: left");
    std::lock_guard<std::mutex> lock(mDoneMutex);
    mDone = true;
    mDoneCv.notify_all();
}

void Hall::Leave()
{
    Post([](Hall &h) { h.Shutdown(); });
    {
        std::unique_lock<std::mutex> lock(mDoneMutex);
        mDoneCv.wait_for(lock, std::chrono::milliseconds(kCloseTimeoutMs + 2000), [this] { return mDone; });
    }
    mLoop.Stop();
}

std::shared_ptr<Hall> Hall::Enter(Row row, const std::string &name, const std::string &tag, std::string &error)
{
    RtcInit();
    Seat seat;
    Fail fail;
    if (!TakeSeat(row, row.base, "", kSeats, seat, fail)) {
        error = fail.code + ": " + fail.message;
        return nullptr;
    }
    std::shared_ptr<Hall> hall(new Hall());
    hall->mRow = row;
    hall->mCode = row.base;
    std::string typed = FirstChars(CleanText(name), kMaxName);
    hall->mNameOk = CheckName(typed, hall->mName) == Refusal::None;
    hall->mTag = tag;
    /* (Adopted before the game can ask: what it reads is current.) */
    auto adopted = std::make_shared<std::promise<void>>();
    std::future<void> done = adopted->get_future();
    hall->Post([seat, adopted](Hall &h) {
        h.Adopt(seat);
        h.After(kHeartbeatMs, [](Hall &me) { me.Heartbeat(); });
        h.After(1000, [](Hall &me) { me.EachSecond(); });
        adopted->set_value();
    });
    done.wait_for(std::chrono::seconds(5));
    return hall;
}

} // namespace wcl

/* -- the C API --------------------------------------------------------------------- */

struct wclobby_hall {
    std::shared_ptr<wcl::Hall> hall;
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

/* Copies s into out, cut at a character, NUL-terminated. */
void CopyOut(const std::string &s, char *out, size_t size)
{
    if (!out || size == 0)
        return;
    size_t n = std::min(s.size(), size - 1);
    while (n > 0 && n < s.size() && (static_cast<unsigned char>(s[n]) & 0xc0) == 0x80)
        n--;
    std::memcpy(out, s.data(), n);
    out[n] = '\0';
}

std::string TextOf(const char *p)
{
    return p ? wcl::Lossy(p) : "";
}

} // namespace

extern "C" {

wclobby_hall_t *wclobby_hall_enter(const char *server, const char *origin, const char *hall_code, const char *name,
                                   const char *game_tag, char *err, size_t err_len)
{
    auto refuse = [&](const std::string &message) -> wclobby_hall_t * {
        wcl::Log(wcl::LOG_ERROR, "hall: " + message);
        WriteError(err, err_len, message);
        return nullptr;
    };
    if (!server)
        return refuse("invalid-options: the server is required");
    wcl::Row row;
    std::string error;
    if (!wcl::SignalingUrl(server, row.url, error))
        return refuse(error);
    row.base = hall_code && *hall_code ? hall_code : wcl::kLobbyCode;
    if (!wcl::ValidCode(row.base) || row.base.size() > 62)
        return refuse("invalid-options: a lobby's code is 4-62 characters of A-Z a-z 0-9 _ -");
    row.origin = origin ? std::string(origin) : wcl::DefaultOrigin(row.url);
    wcl::Log(wcl::LOG_INFO, "hall: entering " + row.base + " at " + server);
    auto hall = wcl::Hall::Enter(row, TextOf(name), TextOf(game_tag), error);
    if (!hall)
        return refuse("entering the lobby failed: " + error);
    return new wclobby_hall{hall};
}

void wclobby_hall_leave(wclobby_hall_t *h)
{
    if (!h)
        return;
    h->hall->Leave();
    delete h;
}

void wclobby_hall_set_room(wclobby_hall_t *h, const char *code, const char *game, int free_seats)
{
    std::lock_guard<std::mutex> lock(h->hall->mBoardMutex);
    if (code && *code)
        h->hall->mBoard.room = wcl::OwnRoom{TextOf(code), TextOf(game), std::max(0, std::min(free_seats, 255))};
    else
        h->hall->mBoard.room.reset();
}

int wclobby_hall_say(wclobby_hall_t *h, const char *text)
{
    double now = wcl::NowMs();
    std::string line;
    {
        std::lock_guard<std::mutex> lock(h->hall->mBoardMutex);
        auto &b = h->hall->mBoard;
        if (!b.inside)
            return WCLOBBY_HALL_OUT;
        if (wcl::CheckMessage(TextOf(text), line) != wcl::Refusal::None)
            return WCLOBBY_HALL_RULES;
        if (!b.mine.Take(now, wcl::LineEvery(b.others + 1, false)))
            return WCLOBBY_HALL_WAIT;
        b.Line(b.name + ": " + line);
    }
    h->hall->Say(line);
    return WCLOBBY_HALL_SENT;
}

int wclobby_hall_take_line(wclobby_hall_t *h, char *line, size_t size)
{
    if (!line || size == 0)
        return 0;
    std::lock_guard<std::mutex> lock(h->hall->mBoardMutex);
    auto &lines = h->hall->mBoard.lines;
    if (lines.empty())
        return 0;
    CopyOut(lines.front(), line, size);
    lines.pop_front();
    return 1;
}

int wclobby_hall_pilots(wclobby_hall_t *h)
{
    std::lock_guard<std::mutex> lock(h->hall->mBoardMutex);
    auto &b = h->hall->mBoard;
    return b.inside ? int(b.others) + 1 : 0;
}

void wclobby_hall_ask_rooms(wclobby_hall_t *h)
{
    {
        std::lock_guard<std::mutex> lock(h->hall->mBoardMutex);
        auto &b = h->hall->mBoard;
        if (!b.inside)
            return;
        if (!b.asking) {
            b.rooms.clear();
            b.asking = true;
        }
    }
    h->hall->AskRooms();
}

int wclobby_hall_take_room(wclobby_hall_t *h, char *code, size_t code_size, char *game, size_t game_size,
                           int *free_seats)
{
    std::lock_guard<std::mutex> lock(h->hall->mBoardMutex);
    auto &b = h->hall->mBoard;
    if (b.rooms.empty())
        return b.asking ? 0 : -1;
    wcl::OpenRoom r = b.rooms.front();
    b.rooms.pop_front();
    CopyOut(r.code, code, code_size);
    CopyOut(r.game, game, game_size);
    if (free_seats)
        *free_seats = r.free;
    return 1;
}

} // extern "C"
