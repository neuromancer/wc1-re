#include "chatfilter.h"

#include <algorithm>
#include <cstdlib>
#include <regex>
#include <vector>

#include <utf8proc.h>

namespace wcl {

const char *const kGameTags[15] = {"WC1", "WC2", "SM2", "SO1", "SO2", "SO3", "RV", "TF",
                                   "PRV", "PRF", "TV",  "RAP", "TFD", "ARM", "PG"};
const char kLobbyCode[] = "WC-LOBBY";

bool IsGameTag(const std::string &tag)
{
    for (const char *t : kGameTags)
        if (tag == t)
            return true;
    return false;
}

std::string LobbyCode(size_t n, const std::string &base)
{
    return n == 0 ? base : base + std::to_string(n - 1);
}

namespace {

std::string Upper(std::string s)
{
    for (auto &c : s)
        c = char(toupper((unsigned char)c));
    return s;
}

/* -- characters ------------------------------------------------------------ */

std::u32string Decode(const std::string &utf8)
{
    std::u32string out;
    const auto *p = reinterpret_cast<const utf8proc_uint8_t *>(utf8.data());
    utf8proc_ssize_t left = utf8proc_ssize_t(utf8.size());
    while (left > 0) {
        utf8proc_int32_t cp;
        utf8proc_ssize_t n = utf8proc_iterate(p, left, &cp);
        if (n <= 0) {
            out.push_back(0xfffd);
            p++;
            left--;
            continue;
        }
        out.push_back(char32_t(cp));
        p += n;
        left -= n;
    }
    return out;
}

std::string Encode(const std::u32string &text)
{
    std::string out;
    for (char32_t c : text) {
        utf8proc_uint8_t buf[4];
        utf8proc_ssize_t n = utf8proc_encode_char(utf8proc_int32_t(c), buf);
        out.append(reinterpret_cast<const char *>(buf), size_t(n));
    }
    return out;
}

std::string Normalized(const std::string &utf8, utf8proc_option_t options)
{
    utf8proc_uint8_t *out = nullptr;
    std::string valid = Encode(Decode(utf8));
    utf8proc_ssize_t n = utf8proc_map(reinterpret_cast<const utf8proc_uint8_t *>(valid.data()),
                                      utf8proc_ssize_t(valid.size()), &out,
                                      utf8proc_option_t(options | UTF8PROC_STABLE));
    if (n < 0)
        return valid;
    std::string result(reinterpret_cast<const char *>(out), size_t(n));
    std::free(out);
    return result;
}

bool Invisible(char32_t c)
{
    return c == 0xad || c == 0x61c || (c >= 0x200b && c <= 0x200f) || (c >= 0x202a && c <= 0x202e) ||
           (c >= 0x2060 && c <= 0x206f) || c == 0xfeff || (c >= 0xfff9 && c <= 0xfffb);
}

bool Control(char32_t c)
{
    return c <= 0x1f || (c >= 0x7f && c <= 0x9f) || c == 0x2028 || c == 0x2029;
}

/* JavaScript's \s, less what the two above have taken out already. */
bool JsSpace(char32_t c)
{
    return c == ' ' || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) || c == 0x202f || c == 0x205f ||
           c == 0x3000;
}

/* -- links ----------------------------------------------------------------- */

const char kTlds[] =
    "com|net|org|io|gg|xyz|ru|cn|co|uk|de|fr|tv|ly|info|biz|app|dev|link|site|online|top|club|shop|live|cc|ca|au|"
    "nl|se|fi|pl|es|br|jp|kr|ch|eu|edu|gov|icu|win|vip|click|page|fun|pro|tk|ml|ga|cf|gq|onion|art|blog|cloud|"
    "store|tech|space|world|today|life|games|game|chat|social|wiki|news|media|video|stream|download|website|mobi|"
    "ai|ws|su|ua|cz|sk|hu|ro|bg|gr|tr|il|za|mx|nz|sg|hk|tw|vn|ie|pt|dk";
const char kSpacedTlds[] = "com|net|org|io|gg|xyz|ru|cn|info|biz";

struct LinkRules {
    std::regex dotBracket;
    std::regex dotWord;
    std::regex dotSpaced;
    std::vector<std::regex> rules;
};

/* (The page's lookaheads become a captured group put back; \b and \d are
 * ASCII here, as there.) */
const LinkRules &Links()
{
    static const LinkRules rules = [] {
        auto re = [](const std::string &s, bool icase = true) {
            return std::regex(s, icase ? std::regex::ECMAScript | std::regex::icase : std::regex::ECMAScript);
        };
        LinkRules r;
        r.dotBracket = re(R"(\s*[\[({<]\s*(?:dot|\.)\s*[\])}>]\s*)");
        r.dotWord = re(std::string(R"(\s+(?:dot|d0t)\s+((?:)") + kTlds + R"()\b))");
        r.dotSpaced = re(std::string(R"(\s*\.\s*((?:)") + kSpacedTlds + R"()\b))");
        r.rules.push_back(re(R"(h(?:tt|xx)ps?\b)"));
        r.rules.push_back(re("://", false));
        r.rules.push_back(re(R"(\bwww[0-9]*\s*\.)"));
        r.rules.push_back(re(std::string(R"([a-z0-9-]\.(?:)") + kTlds + R"()(?:[^a-z0-9-]|$))"));
        r.rules.push_back(re(R"([a-z0-9-]\.[a-z]{2,}/\S)"));
        r.rules.push_back(re(R"(\b[0-9]{1,3}(?:\.[0-9]{1,3}){3}\b)", false));
        return r;
    }();
    return rules;
}

/* -- language -------------------------------------------------------------- */

const char kRoots[] =
    "fuck phuck shit cunt bitch nigg faggot whore slut asshole arsehole asswipe asshat jackass dumbass smartass "
    "fatass bastard cocksuck dickhead dickwad pussy blowjob handjob rimjob jizz dildo porn cumshot gangbang clitoris "
    "masturbat ejaculat orgasm molest pedoph paedoph retard tranny shemale wetback towelhead raghead jigaboo "
    "mongoloid libtard hitler bollock douche";
const char kWords[] =
    "ass arse cock dick prick tit titty titties boob boobies cum cumming anal anus penis vagina clit boner horny fap "
    "milf hentai bdsm incest pedo rape raped raping rapist fag homo lesbo dyke spaz tard nig negro coon chink gook "
    "jap wop dago kike heeb spic beaner honky injun paki darkie darky pikey kkk nazi heil skank thot twat tosser "
    "turd xxx wtf stfu gtfo omfg lmfao mofo kys fuk fuq fck fcuk phuk biatch beotch dammit damnit goddamn "
    "goddammit goddamned wank+ piss+ crap+ damn+ bugger+";
const char kInnocent[] =
    "scunthorpe shitake shitakes shiitake shiitakes mishit mishits matsushita yamashita kinoshita morishita "
    "takeshita pussycat pussycats pussyfoot pussyfooting pussywillow retardant retardants niggle niggles niggled "
    "niggling snigger sniggers sniggered sniggering niggard niggardly rapping annal annals";

std::vector<std::string> Split(const std::string &s)
{
    std::vector<std::string> out;
    size_t i = 0;
    while (i < s.size()) {
        size_t j = s.find(' ', i);
        if (j == std::string::npos)
            j = s.size();
        if (j > i)
            out.push_back(s.substr(i, j - i));
        i = j + 1;
    }
    return out;
}

/* The signs a letter is spelled with. */
const char *Look(char c)
{
    switch (c) {
    case 'a':
        return "a4@";
    case 'b':
        return "b8";
    case 'e':
        return "e3";
    case 'g':
        return "g9";
    case 'i':
        return "i1!|";
    case 'l':
        return "l1|";
    case 'o':
        return "o0";
    case 's':
        return "s5$z";
    case 't':
        return "t7+";
    case 'u':
        return "uv";
    default:
        return "";
    }
}

std::string EscapeSign(char c)
{
    return isalnum((unsigned char)c) ? std::string(1, c) : std::string("\\") + c;
}

/* Every letter one or more times (a doubled one at least twice); inside a
 * word of four letters or more a star may stand for any letter. */
std::string Pattern(const std::string &w)
{
    std::string out;
    size_t i = 0;
    while (i < w.size()) {
        size_t n = 1;
        while (i + n < w.size() && w[i + n] == w[i])
            n++;
        bool inner = i > 0 && i + n < w.size() && w.size() > 3;
        std::string signs = Look(w[i]);
        if (signs.empty())
            signs = std::string(1, w[i]);
        out += '[';
        for (char c : signs)
            out += EscapeSign(c);
        if (inner)
            out += "\\*";
        out += ']';
        out += n > 1 ? "{" + std::to_string(n) + ",}" : "+";
        i += n;
    }
    return out;
}

struct Language {
    std::regex root;
    std::regex word;
    std::vector<std::string> innocent;
};

const Language &Lang()
{
    static const Language lang = [] {
        Language l;
        std::string roots, words;
        for (const auto &r : Split(kRoots))
            roots += (roots.empty() ? "" : "|") + Pattern(r);
        for (const auto &w : Split(kWords)) {
            std::string p;
            if (!w.empty() && w.back() == '+')
                p = Pattern(w.substr(0, w.size() - 1)) +
                    R"((?:[s5$z]|[e3][s5$z]|[e3]d|[i1!][n]g?[s5$z]?|[e3]r[s5$z]?|y)?)";
            else
                p = Pattern(w) + R"((?:[s5$z]|[e3][s5$z])?)";
            words += (words.empty() ? "" : "|") + p;
        }
        l.root = std::regex(roots, std::regex::ECMAScript | std::regex::optimize);
        l.word = std::regex("^(?:" + words + ")$", std::regex::ECMAScript | std::regex::optimize);
        l.innocent = Split(kInnocent);
        return l;
    }();
    return lang;
}

/* Greek and Cyrillic letters that look like Latin ones. */
char32_t Lookalike(char32_t c)
{
    switch (c) {
    case 0x430: return 'a';
    case 0x432: return 'b';
    case 0x441: return 'c';
    case 0x435: return 'e';
    case 0x43d: return 'h';
    case 0x456: return 'i';
    case 0x43a: return 'k';
    case 0x43c: return 'm';
    case 0x43e: return 'o';
    case 0x440: return 'p';
    case 0x455: return 's';
    case 0x442: return 't';
    case 0x443: return 'y';
    case 0x445: return 'x';
    case 0x3b1: return 'a';
    case 0x3b2: return 'b';
    case 0x3b5: return 'e';
    case 0x3b9: return 'i';
    case 0x3ba: return 'k';
    case 0x3bd: return 'v';
    case 0x3bf: return 'o';
    case 0x3c1: return 'p';
    case 0x3c4: return 't';
    case 0x3c5: return 'u';
    case 0x3c7: return 'x';
    default: return c;
    }
}

std::u32string Fold(const std::string &text)
{
    std::u32string out;
    for (char32_t c : Decode(Normalized(text, utf8proc_option_t(UTF8PROC_DECOMPOSE | UTF8PROC_COMPAT)))) {
        if (c >= 0x300 && c <= 0x36f)
            continue;
        out.push_back(Lookalike(char32_t(utf8proc_tolower(utf8proc_int32_t(c)))));
    }
    return out;
}

bool TokenChar(char32_t c)
{
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '@' || c == '$' || c == '!' || c == '|' ||
           c == '+' || c == '*';
}

bool AsciiAlnum(char c)
{
    return isalnum((unsigned char)c) != 0;
}

Refusal Check(const std::string &text, size_t max, std::string &cleaned)
{
    cleaned = CleanText(text);
    if (cleaned.empty())
        return Refusal::Empty;
    if (Decode(cleaned).size() > max)
        return Refusal::Long;
    if (HasLink(cleaned))
        return Refusal::Link;
    if (IsProfane(cleaned))
        return Refusal::Profane;
    return Refusal::None;
}

} // namespace

bool IsLobbyCode(const std::string &code, const std::string &base)
{
    std::string c = Upper(code), b = Upper(base);
    if (c.compare(0, b.size(), b) != 0)
        return false;
    for (size_t i = b.size(); i < c.size(); i++)
        if (!isdigit((unsigned char)c[i]))
            return false;
    return true;
}

const char *RefusalName(Refusal why)
{
    switch (why) {
    case Refusal::Empty:
        return "Empty";
    case Refusal::Long:
        return "Long";
    case Refusal::Link:
        return "Link";
    case Refusal::Profane:
        return "Profane";
    default:
        return "None";
    }
}

std::string Lossy(const std::string &bytes)
{
    return Encode(Decode(bytes));
}

std::string CleanText(const std::string &text)
{
    std::u32string spaced;
    for (char32_t c : Decode(Normalized(text, utf8proc_option_t(UTF8PROC_COMPOSE | UTF8PROC_COMPAT)))) {
        if (Invisible(c))
            continue;
        spaced.push_back(Control(c) ? U' ' : c);
    }
    std::u32string out, word;
    for (size_t i = 0; i <= spaced.size(); i++) {
        if (i == spaced.size() || JsSpace(spaced[i])) {
            if (!word.empty()) {
                if (!out.empty())
                    out.push_back(U' ');
                out += word;
                word.clear();
            }
        } else
            word.push_back(spaced[i]);
    }
    return Encode(out);
}

bool HasLink(const std::string &text)
{
    const LinkRules &r = Links();
    std::string t = CleanText(text);
    t = std::regex_replace(t, r.dotBracket, ".");
    t = std::regex_replace(t, r.dotWord, ".$1");
    t = std::regex_replace(t, r.dotSpaced, ".$1");
    for (const auto &rule : r.rules)
        if (std::regex_search(t, rule))
            return true;
    return false;
}

bool IsProfane(const std::string &text)
{
    const Language &lang = Lang();
    std::u32string folded = Fold(CleanText(text));
    /* The tokens, as ASCII (TokenChar takes nothing else), and each bare of
     * its signs at either end. */
    std::vector<std::pair<std::string, std::string>> tokens;
    std::string raw;
    for (size_t i = 0; i <= folded.size(); i++) {
        if (i < folded.size() && TokenChar(folded[i])) {
            raw.push_back(char(folded[i]));
            continue;
        }
        if (raw.empty())
            continue;
        size_t a = 0, b = raw.size();
        while (a < b && !AsciiAlnum(raw[a]))
            a++;
        while (b > a && !AsciiAlnum(raw[b - 1]))
            b--;
        tokens.emplace_back(raw, raw.substr(a, b - a));
        raw.clear();
    }
    /* Letters spaced out, "f u c k", are a word. */
    std::vector<std::string> words;
    std::string run;
    tokens.emplace_back("", "");
    for (const auto &token : tokens) {
        const std::string &tokenRaw = token.first;
        const std::string &bare = token.second;
        if (bare.size() == 1 && AsciiAlnum(bare[0])) {
            run += bare;
            continue;
        }
        if (run.size() >= 3)
            words.push_back(run);
        run.clear();
        if (!tokenRaw.empty()) {
            words.push_back(tokenRaw);
            if (!bare.empty() && bare != tokenRaw)
                words.push_back(bare);
        }
    }
    for (const auto &w : words) {
        bool digits = std::all_of(w.begin(), w.end(), [](char c) { return isdigit((unsigned char)c) != 0; });
        bool innocent = std::find(lang.innocent.begin(), lang.innocent.end(), w) != lang.innocent.end();
        if (digits || innocent)
            continue;
        if (std::regex_match(w, lang.word) || std::regex_search(w, lang.root))
            return true;
    }
    return false;
}

Refusal CheckMessage(const std::string &text, std::string &cleaned)
{
    return Check(text, kMaxChars, cleaned);
}

Refusal CheckName(const std::string &name, std::string &cleaned)
{
    return Check(name, kMaxName, cleaned);
}

std::string FirstChars(const std::string &text, size_t max)
{
    std::u32string chars = Decode(text);
    if (chars.size() > max)
        chars.resize(max);
    return Encode(chars);
}

double LineEvery(size_t pilots, bool receiving)
{
    const double every = 10000, slack = 2000, quiet = 1000, quietSlack = 300;
    const size_t busyFrom = 8, margin = 2;
    bool busy = pilots >= busyFrom + (receiving ? margin : 0);
    double base = busy ? every : quiet;
    return base - (receiving ? (busy ? slack : quietSlack) : 0.0);
}

bool Bucket::Take(double now, double every)
{
    if (now > mAt)
        mTokens = std::min(mBurst, mTokens + (now - mAt) / every);
    mAt = std::max(mAt, now);
    if (mTokens < 1.0)
        return false;
    mTokens -= 1.0;
    return true;
}

} // namespace wcl
