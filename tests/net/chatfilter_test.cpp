/* The public lobby's chat rules (src/port/net/wclobby/chatfilter.cpp) against
 * the lines dosbox3d checks them with (scripts/web-chatfilter-test.mjs and
 * wclobby/src/chatfilter.rs's tests). */
#include <cstdio>
#include <string>
#include <vector>

#include "net/wclobby/chatfilter.h"

using namespace wcl;

static int failures = 0;

static void Expect(bool ok, const std::string &what)
{
    if (!ok) {
        std::printf("FAIL: %s\n", what.c_str());
        failures++;
    }
}

static Refusal Message(const std::string &text)
{
    std::string cleaned;
    return CheckMessage(text, cleaned);
}

int main()
{
    const std::vector<std::string> clean = {
        "Hellcat or Rapier?", "see you in Hell's Kitchen", "what the hell", "hell yes", "HELLCAT V",
        "my cockpit is on fire", "cocky pilot, that Maniac", "assault on the Ralari", "pass the class, assume nothing",
        "Jazz and Doomsday", "Scimitar, Hornet, Raptor, Rapier", "Dralthi Salthi Krant Gratha Jalthi",
        "Fralthi Ralari Dorkir Lumbari Snakeir", "Sartha Drakhri Jalkehi Grikath Kamekh Strakha", "K'Tithrak Mang",
        "Ghorah Khar, Gwynedd, Niven", "Enyo 1 then McAuliffe", "Port Hedland, Kurasawa, Rostov",
        "Tiger's Claw, Concordia", "Bloodfang!", "Maverick Spirit Angel Paladin Iceman Bossman Hunter Knight",
        "Hobbes Stingray Shadow Bear Downtown", "Thrakhath and the Kilrathi", "title screen", "Saturn's rings",
        "my therapist says", "analysis of the mission", "the canal", "a classic", "bass boost", "grasshopper",
        "wristwatch, saltwater", "raccoon", "mustard and custard", "tardy again", "Japan", "spice", "Dickens",
        "Scunthorpe", "shiitake", "niggle", "debugger", "snigger", "cumin", "document", "push it", "is hit",
        "it's hit", "who are you", "as soon as", "pass", "WC1-8008 anyone?", "WC2-7175 Enyo", "80085", "5 kills",
        "I am ok", "A B C", "W A S D", "wc.exe and sm2.exe", "drop your wc.zip", "ready? go!", "nice shot!!",
        "kill them all", "die, hairball", "you suck at this", "killed by a Jalthi", "Gimle 2 is hard",
        "2 seats, WC1-4821", "anyone for SO1?", "Secret Missions 2", "$100", "c++", "50%", "#1", "@Maverick hi",
    };
    for (const auto &t : clean)
        Expect(Message(t) == Refusal::None, std::string("clean line refused: ") + t + " (" +
                                                RefusalName(Message(t)) + ")");

    const std::vector<std::string> profane = {
        "fuck", "FUCK YOU", "fucking hell", "fuuuuck", "f u c k", "f.u.c.k", "f-u-c-k", "fvck", "f*ck", "f**k",
        "phuck", "motherfucker", "clusterfuck", "fucker", "fuk", "fck", "shit", "sh1t", "sh!t", "$hit", "shiiit",
        "s h i t", "bullshit", "shithead", "sh*t", "s**t", "shitty", "bitch", "b1tch", "b!tch", "bitches", "biatch",
        "son of a bitch", "cunt", "c*nt", "cvnt", "asshole", "a$$hole", "ass", "a55", "@ss", "a s s", "asses",
        "arse", "dumbass", "jackass", "dick", "d1ck", "dickhead", "cock", "c0ck", "cocksucker", "prick", "pussy",
        "tits", "t1ts", "boobs", "b00bs", "wanker", "twat", "bastard", "slut", "whore", "wh0re", "piss off",
        "pissed", "crap", "crappy", "damn", "damned", "goddamn", "dammit", "wtf", "stfu", "gtfo", "kys", "nigger",
        "n1gger", "nigga", "faggot", "fag", "retard", "retarded", "tranny", "kike", "spic", "chink", "gook", "coon",
        "paki", "nazi", "heil hitler", "porn", "p0rn", "blowjob", "dildo", "jizz", "cum", "rape", "rapist", "pedo",
        "hentai", "milf", "you fucking idiot", "what a sh1tty game", "youfuckingidiot", "FUCK!", "shit.", "(ass)",
        "ass!", "\xd0\xb0ss", "fu\xd1\x81k",
    };
    for (const auto &t : profane)
        Expect(Message(t) == Refusal::Profane, "profane line: " + t + " (" + RefusalName(Message(t)) + ")");

    const std::vector<std::string> links = {
        "http://example.com", "https://example.com/x", "hxxp://bad", "go to www.example.net", "example.com",
        "EXAMPLE.COM now", "visit my-site.xyz/abc", "discord.gg/abcd", "t.me/channel", "bit.ly/3abc",
        "example . com", "example dot com", "example (dot) com", "example[.]com", "ftp://files",
        "join 12.34.56.78", "fireflyk64.github.io/dosbox", "cheap gold at shop.ru", "a@b.org", "site.online",
        "x.io",
    };
    for (const auto &t : links)
        Expect(Message(t) == Refusal::Link, "link: " + t + " (" + RefusalName(Message(t)) + ")");
    const std::vector<std::string> notLinks = {
        "wc.exe", "SM2.EXE and SO1.EXE", "wc.zip", "v1.01", "1.5 seconds", "e.g. the Rapier", "i.e. now",
        "wait...come on", "ok.go", "Mr.Blair", "and/or", "w/o shields", "1/2", "see you. Nice shot",
        "dosbox.conf", "savegame.wld", "Nav 1, Nav 2.", "ready.Set", "WC1-4821.",
    };
    for (const auto &t : notLinks)
        Expect(!HasLink(t), "not a link: " + t);

    std::string cleaned;
    Expect(Message(std::string(kMaxChars, 'y')) == Refusal::None, "60 characters");
    Expect(Message(std::string(kMaxChars + 1, 'y')) == Refusal::Long, "61 characters");
    Expect(Message("   ") == Refusal::Empty, "empty");
    Expect(CheckMessage("  hello \n\t there\xe2\x80\x8b ", cleaned) == Refusal::None && cleaned == "hello there",
           "cleaned: [" + cleaned + "]");
    Expect(Message("f\xe2\x80\x8buck") == Refusal::Profane, "hidden space");
    Expect(CheckName("Maverick", cleaned) == Refusal::None && CheckName("Hellcat", cleaned) == Refusal::None,
           "names");
    Expect(CheckName(std::string(17, 'x'), cleaned) == Refusal::Long, "long name");
    Expect(CheckName("shithead", cleaned) == Refusal::Profane, "profane name");
    Expect(CheckName("me.example.com", cleaned) == Refusal::Link, "link name");

    Bucket b(kRateBurst, 0.0);
    Expect(b.Take(0, 10000) && b.Take(100, 10000) && !b.Take(200, 10000), "burst");
    Expect(!b.Take(9000, 10000) && b.Take(10100, 10000) && !b.Take(10200, 10000), "refill");
    Expect(LineEvery(1, false) == 1000 && LineEvery(7, false) == 1000 && LineEvery(8, false) == 10000 &&
               LineEvery(32, false) == 10000,
           "sending rate");
    Expect(LineEvery(7, true) == 700 && LineEvery(9, true) == 700 && LineEvery(10, true) == 8000, "receiving rate");

    Expect(LobbyCode(0, kLobbyCode) == "WC-LOBBY" && LobbyCode(1, kLobbyCode) == "WC-LOBBY0" &&
               LobbyCode(11, kLobbyCode) == "WC-LOBBY10",
           "lobby codes");
    Expect(IsLobbyCode("wc-lobby0", kLobbyCode) && !IsLobbyCode("WC-LOBBYX", kLobbyCode), "lobby code match");
    Expect(IsLobbyCode("HALL-X3", "HALL-X") && !IsLobbyCode("WC1-4821", kLobbyCode), "other lobby codes");

    if (failures) {
        std::printf("%d failed\n", failures);
        return 1;
    }
    std::printf("chat rules: OK (%zu lines)\n", clean.size() + profane.size() + links.size() + notLinks.size());
    return 0;
}
