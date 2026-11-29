#include "signaling.h"

#include <cmath>
#include <cstdlib>
#include <mutex>

#include "log.h"

namespace wcl {

void RtcInit()
{
    static std::once_flag once;
    std::call_once(once, [] {
        rtc::InitLogger(rtc::LogLevel::Warning, [](rtc::LogLevel, std::string message) {
            Log(LOG_CHATTER, "rtc: " + message);
        });
    });
}

bool SignalingUrl(const std::string &server, std::string &url, std::string &error)
{
    size_t sep = server.find("://");
    if (sep == std::string::npos) {
        error = "invalid-server-url: invalid server URL: " + server;
        return false;
    }
    std::string scheme = server.substr(0, sep);
    for (auto &c : scheme)
        c = char(tolower((unsigned char)c));
    std::string ws;
    if (scheme == "http" || scheme == "ws")
        ws = "ws";
    else if (scheme == "https" || scheme == "wss")
        ws = "wss";
    else {
        error = "invalid-server-url: unsupported scheme " + scheme + ": in server URL";
        return false;
    }
    std::string rest = server.substr(sep + 3);
    rest = rest.substr(0, rest.find('#'));
    rest = rest.substr(0, rest.find('?'));
    size_t slash = rest.find('/');
    std::string authority = rest.substr(0, slash);
    std::string path = slash == std::string::npos ? "" : rest.substr(slash);
    if (authority.empty()) {
        error = "invalid-server-url: invalid server URL: " + server;
        return false;
    }
    while (!path.empty() && path.back() == '/')
        path.pop_back();
    if (path.size() < 3 || path.compare(path.size() - 3, 3, "/ws") != 0)
        path += "/ws";
    url = ws + "://" + authority + path;
    return true;
}

std::string DefaultOrigin(const std::string &wsUrl)
{
    size_t sep = wsUrl.find("://");
    std::string scheme = sep == std::string::npos ? "wss" : wsUrl.substr(0, sep);
    std::string rest = sep == std::string::npos ? wsUrl : wsUrl.substr(sep + 3);
    return (scheme == "ws" ? "http://" : "https://") + rest.substr(0, rest.find('/'));
}

bool ValidCode(const std::string &code)
{
    if (code.size() < 4 || code.size() > 64)
        return false;
    for (unsigned char c : code)
        if (!isalnum(c) && c != '_' && c != '-')
            return false;
    return true;
}

namespace {

std::vector<std::string> Urls(const json &server)
{
    std::vector<std::string> urls;
    const json &u = server.contains("urls") ? server["urls"] : json();
    if (u.is_string())
        urls.push_back(u.get<std::string>());
    else if (u.is_array())
        for (const auto &one : u)
            if (one.is_string())
                urls.push_back(one.get<std::string>());
    return urls;
}

std::string Text(const json &object, const char *key)
{
    if (!object.is_object() || !object.contains(key) || !object[key].is_string())
        return "";
    return object[key].get<std::string>();
}

void AddServer(std::vector<rtc::IceServer> &out, const std::string &url, const std::string &username,
               const std::string &credential)
{
    try {
        rtc::IceServer server(url);
        if (server.type == rtc::IceServer::Type::Turn) {
            if (server.relayType != rtc::IceServer::RelayType::TurnUdp)
                return;
            server.username = username;
            server.password = credential;
        }
        out.push_back(server);
    } catch (const std::exception &e) {
        Log(LOG_EVENT, std::string("skipping an ICE server: ") + e.what());
    }
}

bool IsStun(const std::string &url)
{
    return url.rfind("stun:", 0) == 0 || url.rfind("stuns:", 0) == 0;
}

} // namespace

std::vector<rtc::IceServer> IceServers(const json &list)
{
    std::vector<rtc::IceServer> out;
    if (!list.is_array())
        return out;
    for (const auto &server : list)
        for (const auto &url : Urls(server))
            AddServer(out, url, Text(server, "username"), Text(server, "credential"));
    return out;
}

std::vector<rtc::IceServer> DirectIceServers(const json &list)
{
    std::vector<rtc::IceServer> out;
    if (!list.is_array())
        return out;
    for (const auto &server : list) {
        auto urls = Urls(server);
        bool stun = !urls.empty();
        for (const auto &url : urls)
            stun = stun && IsStun(url);
        if (stun)
            for (const auto &url : urls)
                AddServer(out, url, "", "");
    }
    if (!out.empty())
        return out;
    std::vector<std::string> seen;
    for (const auto &server : list)
        for (const auto &url : Urls(server)) {
            if (url.rfind("turn:", 0) != 0)
                continue;
            std::string stun = "stun:" + url.substr(5, url.find('?') == std::string::npos ? std::string::npos
                                                                                           : url.find('?') - 5);
            bool known = false;
            for (const auto &s : seen)
                known = known || s == stun;
            if (!known) {
                seen.push_back(stun);
                AddServer(out, stun, "", "");
            }
        }
    return out;
}

json CandidateJson(const rtc::Candidate &candidate)
{
    return json{{"candidate", candidate.candidate()}, {"sdpMid", candidate.mid()}, {"sdpMLineIndex", 0}};
}

void AddCandidate(rtc::PeerConnection &pc, const json &candidate)
{
    std::string line = Text(candidate, "candidate");
    if (line.empty())
        return;
    std::string mid = Text(candidate, "sdpMid");
    try {
        pc.addRemoteCandidate(mid.empty() ? rtc::Candidate(line) : rtc::Candidate(line, mid));
    } catch (const std::exception &e) {
        Log(LOG_EVENT, std::string("an ICE candidate does not fit: ") + e.what());
    }
}

bool Truthy(const json &v)
{
    if (v.is_null())
        return false;
    if (v.is_boolean())
        return v.get<bool>();
    if (v.is_number()) {
        double d = v.get<double>();
        return d != 0.0 && !std::isnan(d);
    }
    if (v.is_string())
        return !v.get<std::string>().empty();
    return true;
}

double Number(const json &v)
{
    if (v.is_null())
        return 0.0;
    if (v.is_boolean())
        return v.get<bool>() ? 1.0 : 0.0;
    if (v.is_number())
        return v.get<double>();
    if (v.is_string()) {
        std::string s = v.get<std::string>();
        size_t a = s.find_first_not_of(" \t\n\r\f\v");
        if (a == std::string::npos)
            return 0.0;
        size_t b = s.find_last_not_of(" \t\n\r\f\v");
        s = s.substr(a, b - a + 1);
        char *end = nullptr;
        double d = std::strtod(s.c_str(), &end);
        return end && *end == '\0' ? d : NAN;
    }
    return NAN;
}

size_t JsLength(const std::string &utf8)
{
    size_t n = 0;
    for (size_t i = 0; i < utf8.size();) {
        unsigned char c = (unsigned char)utf8[i];
        size_t len = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
        n += len == 4 ? 2 : 1;
        i += len;
    }
    return n;
}

} // namespace wcl
