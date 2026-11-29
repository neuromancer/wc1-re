/* What the rooms and the public lobby share about the lobby server and its
 * WebRTC links: its address, the ICE servers it hands out, and the ICE
 * candidates as the browsers write them. */
#ifndef SDL_PORT_NET_WCLOBBY_SIGNALING_H
#define SDL_PORT_NET_WCLOBBY_SIGNALING_H

#include <string>
#include <vector>

#include <rtc/rtc.hpp>

#include <nlohmann/json.hpp>

namespace wcl {

using json = nlohmann::json;

/* libdatachannel's warnings go to the log. */
void RtcInit();

/* "https://host[:port][/path]" -> "wss://host[:port][/path]/ws"; false with
 * the reason in error. */
bool SignalingUrl(const std::string &server, std::string &url, std::string &error);
/* The http(s) origin of a ws(s) URL. */
std::string DefaultOrigin(const std::string &wsUrl);
/* 4-64 characters of [A-Za-z0-9_-]. */
bool ValidCode(const std::string &code);

/* A server's RTCIceServer list (TURN over UDP only: libjuice's). */
std::vector<rtc::IceServer> IceServers(const json &list);
/* The direct set: its STUN servers, or STUN on its TURN servers' ports. */
std::vector<rtc::IceServer> DirectIceServers(const json &list);

json CandidateJson(const rtc::Candidate &candidate);
/* Adds an RTCIceCandidateInit; the end of the candidates adds nothing. */
void AddCandidate(rtc::PeerConnection &pc, const json &candidate);

/* JavaScript's truthiness and Number(), for the pages' messages. */
bool Truthy(const json &v);
double Number(const json &v);
/* The length JavaScript gives a string (UTF-16 units). */
size_t JsLength(const std::string &utf8);

} // namespace wcl

#endif
