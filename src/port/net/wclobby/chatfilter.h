/* The public lobby's rules (dosbox3d's web/chatfilter.js), for a native pilot
 * in it: what may be said there and what a callsign may be, and how often.
 * Every page drops what breaks them, so a native one keeps them for its own
 * lines and for what arrives, as the page does. */
#ifndef SDL_PORT_NET_WCLOBBY_CHATFILTER_H
#define SDL_PORT_NET_WCLOBBY_CHATFILTER_H

#include <cstddef>
#include <string>

namespace wcl {

const size_t kMaxChars = 60;
const size_t kMaxName = 16;
extern const char *const kGameTags[15];
extern const char kLobbyCode[];

bool IsGameTag(const std::string &tag);
/* The lobby's own codes: base, base0, base1, ... (n = 0, 1, 2, ...). */
std::string LobbyCode(size_t n, const std::string &base);
bool IsLobbyCode(const std::string &code, const std::string &base);

enum class Refusal { None, Empty, Long, Link, Profane };
const char *RefusalName(Refusal why);

/* One line: invisible characters go, control characters become spaces,
 * single spaces, trimmed. */
std::string CleanText(const std::string &text);
bool HasLink(const std::string &text);
bool IsProfane(const std::string &text);
/* The line (or callsign) as the lobby takes it, cleaned, or why not. */
Refusal CheckMessage(const std::string &text, std::string &cleaned);
Refusal CheckName(const std::string &name, std::string &cleaned);
/* Up to max characters of text, cut at a character. */
std::string FirstChars(const std::string &text, size_t max);
/* UTF-8 with what is not UTF-8 replaced, as Rust's to_string_lossy. */
std::string Lossy(const std::string &bytes);

/* The page's RATE: two lines to start with, then one every ten seconds from
 * eight pilots up and one a second among fewer; a receiver is a little more
 * generous than a sender. */
const double kRateBurst = 2.0;
/* Milliseconds between lines among so many pilots. */
double LineEvery(size_t pilots, bool receiving);

/* The page's makeBucket: burst tokens, one back every `every` ms. */
class Bucket {
public:
    Bucket(double burst = kRateBurst, double now = 0) : mBurst(burst), mTokens(burst), mAt(now) {}
    /* May one go now?  (Takes its token when it may.) */
    bool Take(double now, double every);

private:
    double mBurst;
    double mTokens;
    double mAt;
};

} // namespace wcl

#endif
