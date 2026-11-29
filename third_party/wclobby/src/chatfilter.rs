//! The public lobby's rules (web/chatfilter.js), for a native pilot in it:
//! what may be said there and what a callsign may be.  Every page drops
//! what breaks them, so a native one keeps them for its own lines and for
//! what arrives, exactly as the page does.

use std::sync::OnceLock;

use regex::Regex;
use unicode_normalization::UnicodeNormalization;

pub const MAX_CHARS: usize = 60;
pub const MAX_NAME: usize = 16;

pub const GAME_TAGS: [&str; 15] = [
    "WC1", "WC2", "SM2", "SO1", "SO2", "SO3", "RV", "TF", "PRV", "PRF", "TV", "RAP", "TFD", "ARM", "PG",
];

pub const LOBBY_CODE: &str = "WC-LOBBY";

/// The lobby's own codes: base, base0, base1, ... (n = 0, 1, 2, ...).
pub fn lobby_code(n: usize, base: &str) -> String {
    if n == 0 {
        base.to_string()
    } else {
        format!("{base}{}", n - 1)
    }
}

pub fn is_lobby_code(code: &str, base: &str) -> bool {
    let c = code.to_uppercase();
    let b = base.to_uppercase();
    c.strip_prefix(b.as_str()).is_some_and(|rest| rest.bytes().all(|d| d.is_ascii_digit()))
}

// -- cleaning ------------------------------------------------------------------

fn invisible(c: char) -> bool {
    matches!(c, '\u{ad}' | '\u{61c}' | '\u{200b}'..='\u{200f}' | '\u{202a}'..='\u{202e}'
        | '\u{2060}'..='\u{206f}' | '\u{feff}' | '\u{fff9}'..='\u{fffb}')
}

fn control(c: char) -> bool {
    matches!(c, '\u{0}'..='\u{1f}' | '\u{7f}'..='\u{9f}' | '\u{2028}' | '\u{2029}')
}

// JavaScript's \s, less what the two above have taken out already.
fn js_space(c: char) -> bool {
    matches!(c, ' ' | '\u{a0}' | '\u{1680}' | '\u{2000}'..='\u{200a}' | '\u{202f}' | '\u{205f}' | '\u{3000}')
}

/// One line: invisible characters go, control characters become spaces,
/// single spaces, trimmed.
pub fn clean_text(text: &str) -> String {
    let spaced: String = text
        .nfkc()
        .filter(|&c| !invisible(c))
        .map(|c| if control(c) { ' ' } else { c })
        .collect();
    spaced.split(js_space).filter(|w| !w.is_empty()).collect::<Vec<_>>().join(" ")
}

// -- links -----------------------------------------------------------------------

const TLDS: &str = "com|net|org|io|gg|xyz|ru|cn|co|uk|de|fr|tv|ly|info|biz|app|dev|link|site|online|top|club|shop|live|cc|ca|au|nl|se|fi|pl|es|br|jp|kr|ch|eu|edu|gov|icu|win|vip|click|page|fun|pro|tk|ml|ga|cf|gq|onion|art|blog|cloud|store|tech|space|world|today|life|games|game|chat|social|wiki|news|media|video|stream|download|website|mobi|ai|ws|su|ua|cz|sk|hu|ro|bg|gr|tr|il|za|mx|nz|sg|hk|tw|vn|ie|pt|dk";
const SPACED_TLDS: &str = "com|net|org|io|gg|xyz|ru|cn|info|biz";

struct LinkRules {
    dot_bracket: Regex,
    dot_word: Regex,
    dot_spaced: Regex,
    rules: Vec<Regex>,
}

// (The page's lookaheads become a captured group put back, and its ASCII \b
// and \d are spelled out.)
fn link_rules() -> &'static LinkRules {
    static RULES: OnceLock<LinkRules> = OnceLock::new();
    RULES.get_or_init(|| {
        let re = |s: &str| Regex::new(s).expect("link rule");
        LinkRules {
            dot_bracket: re(r"(?i)\s*[\[({<]\s*(?:dot|\.)\s*[\])}>]\s*"),
            dot_word: re(&format!(r"(?i)\s+(?:dot|d0t)\s+((?:{TLDS})(?-u:\b))")),
            dot_spaced: re(&format!(r"(?i)\s*\.\s*((?:{SPACED_TLDS})(?-u:\b))")),
            rules: vec![
                re(r"(?i)h(?:tt|xx)ps?(?-u:\b)"),
                re(r"://"),
                re(r"(?i)(?-u:\b)www[0-9]*\s*\."),
                re(&format!(r"(?i)[a-z0-9-]\.(?:{TLDS})(?:[^a-z0-9-]|$)")),
                re(r"(?i)[a-z0-9-]\.[a-z]{2,}/\S"),
                re(r"(?-u:\b)[0-9]{1,3}(?:\.[0-9]{1,3}){3}(?-u:\b)"),
            ],
        }
    })
}

pub fn has_link(text: &str) -> bool {
    let r = link_rules();
    let t = clean_text(text);
    let t = r.dot_bracket.replace_all(&t, ".");
    let t = r.dot_word.replace_all(&t, ".$1");
    let t = r.dot_spaced.replace_all(&t, ".$1");
    r.rules.iter().any(|rule| rule.is_match(&t))
}

// -- language --------------------------------------------------------------------

const ROOTS: &str = "fuck phuck shit cunt bitch nigg faggot whore slut asshole arsehole asswipe asshat jackass dumbass smartass fatass \
    bastard cocksuck dickhead dickwad pussy blowjob handjob rimjob jizz dildo porn cumshot gangbang clitoris masturbat \
    ejaculat orgasm molest pedoph paedoph retard tranny shemale wetback towelhead raghead jigaboo mongoloid libtard hitler \
    bollock douche";
const WORDS: &str = "ass arse cock dick prick tit titty titties boob boobies cum cumming anal anus penis vagina clit boner horny fap milf hentai \
    bdsm incest pedo rape raped raping rapist fag homo lesbo dyke spaz tard nig negro coon chink gook jap wop dago kike heeb \
    spic beaner honky injun paki darkie darky pikey kkk nazi heil skank thot twat tosser turd xxx \
    wtf stfu gtfo omfg lmfao mofo kys fuk fuq fck fcuk phuk biatch beotch \
    dammit damnit goddamn goddammit goddamned wank+ piss+ crap+ damn+ bugger+";
const INNOCENT: &str = "scunthorpe shitake shitakes shiitake shiitakes mishit mishits matsushita yamashita kinoshita morishita takeshita \
    pussycat pussycats pussyfoot pussyfooting pussywillow retardant retardants niggle niggles niggled niggling snigger sniggers \
    sniggered sniggering niggard niggardly rapping annal annals";

// The signs a letter is spelled with.
fn look(c: char) -> &'static str {
    match c {
        'a' => "a4@",
        'b' => "b8",
        'e' => "e3",
        'g' => "g9",
        'i' => "i1!|",
        'l' => "l1|",
        'o' => "o0",
        's' => "s5$z",
        't' => "t7+",
        'u' => "uv",
        _ => "",
    }
}

// Every letter one or more times (a doubled one at least twice); inside a
// word of four letters or more a star may stand for any letter.
fn pattern(word: &str) -> String {
    let w: Vec<char> = word.chars().collect();
    let mut out = String::new();
    let mut i = 0;
    while i < w.len() {
        let mut n = 1;
        while i + n < w.len() && w[i + n] == w[i] {
            n += 1;
        }
        let inner = i > 0 && i + n < w.len() && w.len() > 3;
        let signs = match look(w[i]) {
            "" => w[i].to_string(),
            s => s.to_string(),
        };
        out.push('[');
        for c in signs.chars() {
            out.push_str(&regex::escape(&c.to_string()));
        }
        if inner {
            out.push_str(r"\*");
        }
        out.push(']');
        out.push_str(&if n > 1 { format!("{{{n},}}") } else { "+".to_string() });
        i += n;
    }
    out
}

struct Language {
    root: Regex,
    word: Regex,
    innocent: Vec<&'static str>,
}

fn language() -> &'static Language {
    static LANGUAGE: OnceLock<Language> = OnceLock::new();
    LANGUAGE.get_or_init(|| {
        let roots: Vec<String> = ROOTS.split_whitespace().map(pattern).collect();
        let words: Vec<String> = WORDS
            .split_whitespace()
            .map(|w| match w.strip_suffix('+') {
                Some(stem) => pattern(stem) + r"(?:[s5$z]|[e3][s5$z]|[e3]d|[i1!][n]g?[s5$z]?|[e3]r[s5$z]?|y)?",
                None => pattern(w) + r"(?:[s5$z]|[e3][s5$z])?",
            })
            .collect();
        Language {
            root: Regex::new(&roots.join("|")).expect("roots"),
            word: Regex::new(&format!("^(?:{})$", words.join("|"))).expect("words"),
            innocent: INNOCENT.split_whitespace().collect(),
        }
    })
}

// Greek and Cyrillic letters that look like Latin ones.
fn lookalike(c: char) -> char {
    match c {
        '\u{430}' => 'a', '\u{432}' => 'b', '\u{441}' => 'c', '\u{435}' => 'e', '\u{43d}' => 'h', '\u{456}' => 'i',
        '\u{43a}' => 'k', '\u{43c}' => 'm', '\u{43e}' => 'o', '\u{440}' => 'p', '\u{455}' => 's', '\u{442}' => 't',
        '\u{443}' => 'y', '\u{445}' => 'x',
        '\u{3b1}' => 'a', '\u{3b2}' => 'b', '\u{3b5}' => 'e', '\u{3b9}' => 'i', '\u{3ba}' => 'k', '\u{3bd}' => 'v',
        '\u{3bf}' => 'o', '\u{3c1}' => 'p', '\u{3c4}' => 't', '\u{3c5}' => 'u', '\u{3c7}' => 'x',
        _ => c,
    }
}

fn fold(text: &str) -> String {
    let bare: String = text.nfkd().filter(|c| !('\u{300}'..='\u{36f}').contains(c)).collect();
    bare.to_lowercase().chars().map(lookalike).collect()
}

fn token_char(c: char) -> bool {
    c.is_ascii_lowercase() || c.is_ascii_digit() || "@$!|+*".contains(c)
}

pub fn is_profane(text: &str) -> bool {
    let lang = language();
    let folded = fold(&clean_text(text));
    let mut tokens: Vec<(&str, &str)> = Vec::new();
    for raw in folded.split(|c: char| !token_char(c)) {
        if raw.is_empty() {
            continue;
        }
        let bare = raw.trim_matches(|c: char| !c.is_ascii_alphanumeric());
        tokens.push((raw, bare));
    }
    // Letters spaced out, "f u c k", are a word.
    let mut words: Vec<String> = Vec::new();
    let mut run = String::new();
    for &(raw, bare) in tokens.iter().chain(std::iter::once(&("", ""))) {
        if bare.len() == 1 && bare.chars().all(|c| c.is_ascii_alphanumeric()) {
            run.push_str(bare);
            continue;
        }
        if run.len() >= 3 {
            words.push(run.clone());
        }
        run.clear();
        if !raw.is_empty() {
            words.push(raw.to_string());
            if !bare.is_empty() && bare != raw {
                words.push(bare.to_string());
            }
        }
    }
    words.iter().any(|w| {
        !(w.bytes().all(|d| d.is_ascii_digit()) || lang.innocent.contains(&w.as_str()))
            && (lang.word.is_match(w) || lang.root.is_match(w))
    })
}

// -- the rules together ------------------------------------------------------------

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Refusal {
    Empty,
    Long,
    Link,
    Profane,
}

fn check(text: &str, max: usize) -> Result<String, Refusal> {
    let t = clean_text(text);
    if t.is_empty() {
        Err(Refusal::Empty)
    } else if t.chars().count() > max {
        Err(Refusal::Long)
    } else if has_link(&t) {
        Err(Refusal::Link)
    } else if is_profane(&t) {
        Err(Refusal::Profane)
    } else {
        Ok(t)
    }
}

/// A line of chat as the lobby takes it, cleaned.
pub fn check_message(text: &str) -> Result<String, Refusal> {
    check(text, MAX_CHARS)
}

pub fn check_name(name: &str) -> Result<String, Refusal> {
    check(name, MAX_NAME)
}

// -- how often -------------------------------------------------------------------

/// The page's RATE: two lines to start with, then one every ten seconds
/// from eight pilots up and one a second among fewer; a receiver is a
/// little more generous than a sender.
pub const RATE_BURST: f64 = 2.0;
const RATE_EVERY: f64 = 10000.0;
const RATE_SLACK: f64 = 2000.0;
const RATE_QUIET: f64 = 1000.0;
const RATE_QUIET_SLACK: f64 = 300.0;
const RATE_BUSY_FROM: usize = 8;
const RATE_MARGIN: usize = 2;

/// Milliseconds between lines among so many pilots.
pub fn line_every(pilots: usize, receiving: bool) -> f64 {
    let busy = pilots >= RATE_BUSY_FROM + if receiving { RATE_MARGIN } else { 0 };
    let base = if busy { RATE_EVERY } else { RATE_QUIET };
    base - if receiving { if busy { RATE_SLACK } else { RATE_QUIET_SLACK } } else { 0.0 }
}

/// The page's makeBucket: `burst` tokens, one back every `every` ms.
#[derive(Debug, Clone)]
pub struct Bucket {
    burst: f64,
    tokens: f64,
    at: f64,
}

impl Bucket {
    pub fn new(burst: f64, now: f64) -> Self {
        Bucket { burst, tokens: burst, at: now }
    }
    fn fill(&mut self, now: f64, every: f64) {
        if now > self.at {
            self.tokens = self.burst.min(self.tokens + (now - self.at) / every);
        }
        self.at = self.at.max(now);
    }
    /// May one go now?  (Takes its token when it may.)
    pub fn take(&mut self, now: f64, every: f64) -> bool {
        self.fill(now, every);
        if self.tokens < 1.0 {
            return false;
        }
        self.tokens -= 1.0;
        true
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    // (scripts/web-chatfilter-test.mjs's lines)
    #[test]
    fn language() {
        let clean = [
            "Hellcat or Rapier?", "see you in Hell's Kitchen", "what the hell", "hell yes", "HELLCAT V",
            "my cockpit is on fire", "cocky pilot, that Maniac", "assault on the Ralari", "pass the class, assume nothing", "Jazz and Doomsday",
            "Scimitar, Hornet, Raptor, Rapier", "Dralthi Salthi Krant Gratha Jalthi", "Fralthi Ralari Dorkir Lumbari Snakeir", "Sartha Drakhri Jalkehi Grikath Kamekh Strakha",
            "K'Tithrak Mang", "Ghorah Khar, Gwynedd, Niven", "Enyo 1 then McAuliffe", "Port Hedland, Kurasawa, Rostov", "Tiger's Claw, Concordia", "Bloodfang!",
            "Maverick Spirit Angel Paladin Iceman Bossman Hunter Knight", "Hobbes Stingray Shadow Bear Downtown", "Thrakhath and the Kilrathi",
            "title screen", "Saturn's rings", "my therapist says", "analysis of the mission", "the canal", "a classic", "bass boost", "grasshopper", "wristwatch, saltwater",
            "raccoon", "mustard and custard", "tardy again", "Japan", "spice", "Dickens", "Scunthorpe", "shiitake", "niggle", "debugger", "snigger", "cumin", "document",
            "push it", "is hit", "it's hit", "who are you", "as soon as", "pass", "WC1-8008 anyone?", "WC2-7175 Enyo", "80085", "5 kills", "I am ok", "A B C", "W A S D",
            "wc.exe and sm2.exe", "drop your wc.zip", "ready? go!", "nice shot!!", "kill them all", "die, hairball", "you suck at this", "killed by a Jalthi", "Gimle 2 is hard",
            "2 seats, WC1-4821", "anyone for SO1?", "Secret Missions 2", "$100", "c++", "50%", "#1", "@Maverick hi",
        ];
        for t in clean {
            assert!(check_message(t).is_ok(), "clean line refused: {t} ({:?})", check_message(t));
        }
        let profane = [
            "fuck", "FUCK YOU", "fucking hell", "fuuuuck", "f u c k", "f.u.c.k", "f-u-c-k", "fvck", "f*ck", "f**k", "phuck", "motherfucker", "clusterfuck", "fucker", "fuk", "fck",
            "shit", "sh1t", "sh!t", "$hit", "shiiit", "s h i t", "bullshit", "shithead", "sh*t", "s**t", "shitty",
            "bitch", "b1tch", "b!tch", "bitches", "biatch", "son of a bitch", "cunt", "c*nt", "cvnt", "asshole", "a$$hole", "ass", "a55", "@ss", "a s s", "asses", "arse", "dumbass", "jackass",
            "dick", "d1ck", "dickhead", "cock", "c0ck", "cocksucker", "prick", "pussy", "tits", "t1ts", "boobs", "b00bs", "wanker", "twat", "bastard", "slut", "whore", "wh0re",
            "piss off", "pissed", "crap", "crappy", "damn", "damned", "goddamn", "dammit", "wtf", "stfu", "gtfo", "kys",
            "nigger", "n1gger", "nigga", "faggot", "fag", "retard", "retarded", "tranny", "kike", "spic", "chink", "gook", "coon", "paki", "nazi", "heil hitler",
            "porn", "p0rn", "blowjob", "dildo", "jizz", "cum", "rape", "rapist", "pedo", "hentai", "milf",
            "you fucking idiot", "what a sh1tty game", "youfuckingidiot", "FUCK!", "shit.", "(ass)", "ass!", "\u{430}ss", "fu\u{441}k",
        ];
        for t in profane {
            assert_eq!(check_message(t), Err(Refusal::Profane), "profane line: {t}");
        }
    }

    #[test]
    fn links() {
        let links = [
            "http://example.com", "https://example.com/x", "hxxp://bad", "go to www.example.net", "example.com", "EXAMPLE.COM now", "visit my-site.xyz/abc", "discord.gg/abcd",
            "t.me/channel", "bit.ly/3abc", "example . com", "example dot com", "example (dot) com", "example[.]com", "ftp://files", "join 12.34.56.78", "fireflyk64.github.io/dosbox",
            "cheap gold at shop.ru", "a@b.org", "site.online", "x.io",
        ];
        for t in links {
            assert_eq!(check_message(t), Err(Refusal::Link), "link: {t}");
        }
        let not_links = ["wc.exe", "SM2.EXE and SO1.EXE", "wc.zip", "v1.01", "1.5 seconds", "e.g. the Rapier", "i.e. now", "wait...come on", "ok.go", "Mr.Blair", "and/or", "w/o shields", "1/2",
            "see you. Nice shot", "dosbox.conf", "savegame.wld", "Nav 1, Nav 2.", "ready.Set", "WC1-4821."];
        for t in not_links {
            assert!(!has_link(t), "not a link: {t}");
        }
    }

    #[test]
    fn cleaning_and_length() {
        assert!(check_message(&"y".repeat(MAX_CHARS)).is_ok());
        assert_eq!(check_message(&"y".repeat(MAX_CHARS + 1)), Err(Refusal::Long));
        assert_eq!(check_message("   "), Err(Refusal::Empty));
        assert_eq!(check_message("  hello \n\t there\u{200b} ").as_deref(), Ok("hello there"));
        assert_eq!(check_message("f\u{200b}uck"), Err(Refusal::Profane));
        assert!(check_name("Maverick").is_ok() && check_name("Hellcat").is_ok());
        assert_eq!(check_name(&"x".repeat(17)), Err(Refusal::Long));
        assert_eq!(check_name("shithead"), Err(Refusal::Profane));
        assert_eq!(check_name("me.example.com"), Err(Refusal::Link));
    }

    #[test]
    fn rate() {
        let mut b = Bucket::new(RATE_BURST, 0.0);
        let every = 10000.0;
        assert!(b.take(0.0, every) && b.take(100.0, every) && !b.take(200.0, every));
        assert!(!b.take(9000.0, every) && b.take(10100.0, every) && !b.take(10200.0, every));
        assert_eq!([1, 7, 8, 32].map(|n| line_every(n, false)), [1000.0, 1000.0, 10000.0, 10000.0]);
        assert_eq!([7, 9, 10].map(|n| line_every(n, true)), [700.0, 700.0, 8000.0]);
    }

    #[test]
    fn lobby_codes() {
        assert_eq!([0, 1, 2, 11].map(|n| lobby_code(n, LOBBY_CODE)).join(","), "WC-LOBBY,WC-LOBBY0,WC-LOBBY1,WC-LOBBY10");
        assert!(is_lobby_code("wc-lobby0", LOBBY_CODE) && !is_lobby_code("WC-LOBBYX", LOBBY_CODE));
        assert!(is_lobby_code("HALL-X3", "HALL-X") && !is_lobby_code("WC1-4821", LOBBY_CODE));
    }
}
