# Wing Commander source reconstruction and SDL2 port

This project recreates the source of **Wing Commander** as shipped in *Wing
Commander: The Kilrathi Saga* (1996). The rebuilt `WC1.EXE` matches the
original byte for byte.

It also provides a native port for Windows, Linux, and macOS that plays the
Kilrathi Saga, DOS and FM Towns versions, and Super Wing Commander for the Mac,
its demo and the 3DO.

No original game data or Sega CD voice recordings are included.

Players and modders are invited to discuss wc1-re in the `#wc1-re` channel of
the [Wing Commander Dev Discord](https://discord.gg/p8aKxvWKq).

If you find this project useful, you can [support its development through
GitHub Sponsors](https://github.com/sponsors/neuromancer).

## Supported releases

- *Wing Commander: The Kilrathi Saga* (1996), with Secret Missions 1 and 2
- *Wing Commander I: 35th Anniversary Edition*, from GOG and Steam: both its
  Kilrathi Saga and DOS versions
- *Wing Commander* for DOS (1990), with Secret Missions 1 and 2 and the German
  fan translation
- *Wing Commander* for the FM Towns
- Secret Missions 1.5, the fans' port of *Super Wing Commander*'s Covert
  Missions
- *Super Wing Commander* for the Mac, and its demo
- *Super Wing Commander* for the 3DO
- The Sega CD voice recordings, for voiced dialogue and radio messages

## Screenshots

With the enhanced renderer and, in *Wing Commander*, the double-resolution
HUD text.

<h3 align="center">Wing Commander: The Kilrathi Saga</h3>

| [![A Wing Commander cockpit in combat, with Spirit on the radio](screenshots/wc1-cockpit-combat.png)](screenshots/wc1-cockpit-combat.png) | [![A Kilrathi taunt over the radio, in the double-resolution font](screenshots/wc1-kilrathi-taunt.png)](screenshots/wc1-kilrathi-taunt.png) | [![The chase camera behind the player's fighter, in the original letterbox](screenshots/wc1-chase-camera.png)](screenshots/wc1-chase-camera.png) |
| --- | --- | --- |

<h3 align="center">Super Wing Commander (Mac)</h3>

| [![A Super Wing Commander cockpit with a Salthi in the sights](screenshots/swc-cockpit.png)](screenshots/swc-cockpit.png) | [![A Super Wing Commander dogfight seen from the chase camera](screenshots/swc-chase-camera.png)](screenshots/swc-chase-camera.png) |
| --- | --- |

<h3 align="center">Launcher</h3>

<p align="center">
  <a href="screenshots/launcher-joystick.png"><img src="screenshots/launcher-joystick.png" width="600" alt="The launcher's Joystick tab, showing what each gamepad control does"></a>
</p>

## Download and play

Get the package for your platform from
[GitHub Releases](https://github.com/neuromancer/wc1-re/releases):

- **macOS 15 or later:** open the `.dmg` for Apple Silicon (`arm64`) or Intel
  (`x86_64`) and drag **Wing Commander** into **Applications**.
- **Windows:** run the `-setup.exe` installer.
- **Steam Deck / Linux:** install the `.flatpak` with
  `flatpak install --user ./downloaded.flatpak`, then add **Wing Commander** to
  Steam as a non-Steam game.
- **Portable ZIPs** for Windows, macOS and Linux: extract and run.

Game data is not included. Open the app, pick a detected installation or use
**Add path…** to select the game's folder (a Steam or GOG copy's main folder,
or any folder containing `GAMEDAT`), then select **Start WC1**.

- **Secret Missions:** **Start SM1** and **Start SM2** appear when the
  expansions are installed, and can carry a pilot over from a saved game. For
  Secret Missions 1.5, put `CAMP.015`, `MODULE.015`, `BRIEFING.015` and
  `TITL15.VGA` in `GAMEDAT` and select **Start SM1.5**. It saves its games in
  `GAMEDAT/COVERT.WLD`; to go on with one saved in SM2's file, copy that file
  to `COVERT.WLD`.
- **Languages:** **Español**, **Français** and **Japanese (FM Towns)** are in
  the launcher's **Language** menu. A DOS installation patched with the German
  fan translation plays in German.
- **Music and sound:** the Kilrathi Saga's digital music and effects, or the
  DOS ones on an AdLib or a Roland MT-32. For the MT-32, select a folder with
  your own ROM files under **MT-32 ROMs…**.
- **FM Towns:** copy `WC.EXP` and the whole `GAMEDAT` folder from the CD into a
  writable folder. For CD music, put the disc's CUE sheet beside `WC.EXP` as
  `TOWNS.CUE`.
- **Sega CD voices:** put the recordings in `Data/Voice` beside `GAMEDAT`.
- **Super Wing Commander:** copy the Mac CD's files to a folder, keeping their
  resource forks (MacBinary copies also work), and select it. For the 3DO
  version, copy the disc's files to a folder, keeping their paths (`launchme`,
  `gamedat`, `movies`, `vocals`), and select it. For the demo, unzip the
  [Mac demo](https://archive.org/details/super-wing-commander-demo-1.0.2-mac)
  and select its `SuperWing DEMO` folder.
- **Autosave:** the game saves to slot 8 when a campaign starts or loads and
  after each mission you survive; turn it off under **Gameplay**.

### Set up a stick, throttle and pedals

In the WC1 launcher's **Joystick** tab, choose **HOTAS — multiple devices (WC1)**.
Center the stick and put the throttle at idle. Select **Assign…** beside **Pitch**
and push the stick forward, then assign **Yaw**, **Roll**, and **Throttle** by
following each prompt. The direction you move sets the axis direction.

Select **Fire guns** and squeeze the trigger, or assign a hat direction to
**Lock target**. Move the throttle to check that its reading goes from 0% at idle
to 100% at full power. Press the trigger to see **Pressed** beside **Fire guns**.
Click a binding to replace it, **Clear** to remove it, or **Esc** to cancel recording.
Start WC1 to save. A disconnected device keeps its bindings for the next flight.

## Improvements

- A resizable window, fullscreen, aspect-correct 4:3 presentation, and
  screenshots.
- Gamepads, flight sticks, the Steam Deck and both Steam Controllers, with
  rumble, gyro aiming and WCAT-style four-button controls; the launcher shows
  every binding, changes them, and calibrates the joystick.
- Fixes to the 1996 release, such as correctly scaled planets, static on
  knocked-out cockpit displays and landing on the *Tiger's Claw* from any
  direction; see the
  [Original bugs](https://neuromancer.github.io/wc1-re/original_bugs.html).
- Sound effects balanced against the music and panned with the camera, and the
  mouse wheel on the throttle.
- A game speed choice: **Normal** (the Kilrathi Saga's 20 FPS), **Slow**
  (16 FPS), or `[` and `]` in flight.
- A retry after a lost mission, from its start or from where the autopilot
  last brought you (`C`, X on a gamepad).
- Optional extras: an enhanced renderer that draws ships at full resolution and
  the HUD's text at double resolution, in Trov's double-resolution cockpit font
  for English, German, Spanish and French; Super Wing Commander's flight text
  at the screen's resolution; Smooth spaceflight; EGA colours; the
  restored startup intro; a cockpitless view; fairer asteroid fields, as in
  AllTinker's [WCAT](https://alltinker.itch.io/wcat); and a cheat mode.

## Controls

| Shortcut | Action |
| --- | --- |
| `Cmd+Enter` (macOS), `Alt+Enter` (Windows, Linux) | Toggle fullscreen |
| `Cmd+S` (macOS), `Alt+S` (Windows, Linux) | Save a screenshot: to the Desktop on macOS, else to *Wing Commander Screenshots* in Pictures |
| `Cmd+Q` (macOS) | Quit the game |
| `Ctrl+S` / `Ctrl+M` (spaceflight) | Toggle sound effects / music |
| `Esc` (spaceflight) | Pause; any key resumes |
| `[` / `]` (spaceflight) | Slow the game down / speed it up |
| Mouse wheel (spaceflight) | Change speed |
| Gamepad Start / Back (spaceflight) | Pause / cycle the views |
| `J` (main menu, barracks), `Ctrl+J` (spaceflight) | Calibrate the joystick |

The launcher's **Joystick** and **Keyboard and mouse** tabs show every binding
and change them. In the **Custom** control mode, any gamepad or flight stick
input can take any flight action. The **Steam Deck / Steam Controller 2** mode
follows the layout from [#32](https://github.com/neuromancer/wc1-re/issues/32),
with the rear buttons mirroring the D-pad; the 2026 Steam Controller has the
Deck's controls. The game's SDL 2 predates that controller, so play it through
Steam Input. The **Steam Controller (2015)** mode shares the layout, with the
right pad for yaw and pitch, A for the next target, and the grips mirroring the
left pad's ← and →; without Steam, the game reads that controller itself.
**Mouse turning speed** makes a stick turn no
faster than the mouse usually does, instead of a little above the ship's
rated speed at full push. **Gyro aiming** turns the ship as far as the
controller turns, on top of the sticks, when the game reads a controller with a
gyroscope itself: the Steam Deck, the 2015 Steam Controller, or a PlayStation
or Switch controller.

As in the original, a mission ends only by landing on the *Tiger's Claw*,
ejecting, or dying; quit from the barracks menu.

## Command line

| Option | Effect |
| --- | --- |
| `--gui` | Open the launcher first |
| `--fullscreen`, `--windowed` | Display mode |
| `--campaign=sm1`, `sm2`, `sm15` | Start a Secret Missions campaign |
| `--language=es`, `fr`, `ja` | Spanish, French or Japanese (FM Towns) text |
| `--music=` and `--sound=` with `default`, `adlib` or `mt32` | Music and sound effects |
| `--mt32-roms=DIR`, `--mt32-model=ID`, `--mt32-check` | MT-32 ROM folder and set, and a report of what the folder holds |
| `--flight-fps=N` | Spaceflight frame rate, 8 to 32 |
| `--enhanced`, `--hires-hud`, `--interpolate` | Enhanced renderer, hi-res HUD text, Smooth spaceflight |
| `--joystick-mode=original`, `4button-2axis`, `4button-4axis`, `custom`, `steam-deck`, `steam-controller`, `hotas` | Joystick layout |
| `--joystick-mouse-turning` | A stick turns at the mouse's speed |
| `--gyro-aiming` | A controller's gyroscope turns the ship |
| `--fair-asteroids` | Fewer asteroids and mines, and slower rocks aimed at the ship |
| `--room=CODE` | Meet in a lobbylink room for co-op |
| `--host-game`, `--join=ADDRESS[:PORT]` | Host co-op over TCP, or join the game hosted at that address |
| `--callsign=NAME` | The callsign flown under in co-op |
| `--password=TEXT` | A password for the co-op game: only games given the same one fly together |
| `--pause-forever` | As a co-op host, wait for a paused pilot as long as their game runs, not five minutes |

## Co-op over the network

A port built with `MODERN_NET=1`, as the releases are, flies co-op missions
with the Wing Commander multiplayer of
[dosbox3d](https://github.com/fireflyk64/dosbox3d), native or
[in the browser](https://fireflyk64.github.io/dosbox/): it speaks the same
messages, so any mix of them can share a game. The host's game runs the
mission; each wingman flies their own ship. As in dosbox3d, the settings are
environment variables, which the launcher's **Multiplayer** tab and the
`--room`, `--host-game` and `--join` options also set. In the tab, **Join room**
shows who is in the room, browser players too, with a chat; the host picks the
mission, and its **Start** starts everyone's game. The public lobby, the one the
browser pages share, is there too: its chat, **Advertise my room**, and **Join
open game**:

| Variable | Effect |
| --- | --- |
| `WCROOM=code` | Meet in a lobbylink room (4 to 64 letters, digits, `-` or `_`); the first in hosts. Browser players can only meet this way |
| `WCHOST=address` | Join the game hosted at that address over TCP |
| `WCNET=1` | Host over TCP |
| `WCPORT=port` | The TCP port, 13255 by default |
| `WCPASSWORD=text` | The game's password (up to 64 characters, spaces around it dropped): a host turns away a guest with another, or with none. Unset, the default, asks for none |
| `WCNET_PAUSE=forever` | The host waits for a paused pilot as long as their game runs; unset, the default, five minutes |
| `WCPLAYERS=n` | The seats of a room this game creates: 2, or 3 for two wingmen |
| `WCLOBBY=url` | The lobby server, https://pqrstuvw.xyz/lobbylink by default |
| `MIS=n`, `SERIES=n` | Fly that mission at once, and again after a death |
| `WCCALLSIGN`, `WCLASTNAME` | The pilot's names |
| `WCFPS=n` | The host's frames a second, which set the game's speed |
| `WCROCKS=on`, `soft` or `off`; `WCWINGBUMPS=harmless` or `game` | The host's asteroid fields, and collisions between the players' ships |

A room's guests must know its code. A TCP host (`--host-game`, `WCNET=1`)
listens on every network interface and takes whoever connects, unless the game
has a password (`--password`, the Multiplayer tab's **Password**, or the
page's box beside **Private**): then it flies only with guests given the same
one. The host's password decides: a host with none takes everyone, whatever
they typed. In a room the password is settled when a guest comes in, before
anyone flies: a host with one turns away a guest with another, or none, and
that guest leaves the room, saying why ("*Host*'s game has a password: type it
and join again"); the room's chat says who was turned away. The Password field
is fixed while the tab is in a room. The password is sent as it is, to the
host alone, so it keeps strangers out and is no secret from whoever carries
the link. The launcher remembers playing alone or in a room, never hosting or
joining over TCP nor a password: those are one launch's choice.

In flight, `0` opens a chat line; on the host, `/rocks`, `/bumps` and
`/latency` change those settings. Any pilot's landing, ejection or death ends
the mission for everyone, and the *Tiger's Claw* is landed on from astern.
The flight waits for a pilot who falls behind; the others see "*Callsign*
paused" while they wait for one who has paused. The host leaves a guest behind
whose game has gone (closed, or the machine asleep: nothing sent for 30
seconds), whose game runs but has stopped keeping up (30 seconds), or who has
been paused for five minutes; that guest flies on alone, as a guest does whose
host has gone. Players who trust each other can let a pause last: a host given
`--pause-forever` (`WCNET_PAUSE=forever`) waits for a paused pilot as long as
their game runs.

Over TCP, a wingman joins the host when their game reaches the barracks,
trying for 20 seconds; the host, in the Mission Hangar, waits until its wingman
goes there too, so that they fly the mission from its start. Each wait says so
on the screen, and Escape ends it: the game is played alone, and a wingman who
comes later still joins the host's flight. The host takes IPv4 and IPv6 on its
port (13255 unless `WCPORT` says otherwise), which its firewall must let in.

## Build from source

```sh
git submodule update --init --recursive
make -j modern-gui
```

This needs Python 3.10+, C and C++20 compilers, the LZO2 development package,
CMake, and Rust. On macOS, the first build downloads and builds the release's
SDL2 with support for the Logitech Freedom 2.4. On other platforms, install
the SDL2 development package. The game is written to `out-modern/`.
`make -j` rebuilds the original `WC1.EXE`.

WC1 and WC2 share SDL input, audio output, graphics helpers and launcher controls
through the pinned `sdl2-re` submodule. If you already have a checkout, run
`git submodule update --init sdl2-re` to get the revision WC1 builds against.
[Shared SDL library](https://github.com/neuromancer/sdl2-re)

Co-op comes from [wc1-re-mp](https://github.com/fireflyk64/wc1-re-mp)
(BSD 2-Clause), the submodule `third_party/wc1-re-mp`, with `MODERN_NET=1`
(`make -j modern-gui MODERN_NET=1`), as the releases are built. Without it
the port flies alone and needs neither the submodule nor the network
libraries. Its rooms are C and C++ throughout (lobbylink's C++ client on
libdatachannel and Mbed TLS), and CMake builds them; without CMake (or with
`MODERN_LOBBY=0`) the port has TCP games only. `make check-net` tests the
network messages and the public lobby's chat rules, and
`third_party/wc1-re-mp/tests/crossplay.sh` flies the port with the browser
version in a room on the live lobby server.

On Debian and Ubuntu, the packages are:

```sh
sudo apt install build-essential cmake python3 pkg-config libsdl2-dev \
    liblzo2-dev libfontconfig1-dev libdbus-1-dev      # make modern-gui
sudo apt install clang lld libclang-dev ninja-build   # make (WC1.EXE)
```

## Acknowledgements

Special thanks to:

- [Origin Systems](https://en.wikipedia.org/wiki/Origin_Systems)
  who created *Wing Commander* and developed its *Kilrathi Saga* port;
- [Electronic Arts](https://www.ea.com/) for publishing *Wing Commander: The
  Kilrathi Saga*;
- [GOG](https://www.gog.com/en/game/wing_commander_1_2) for keeping *Wing
  Commander 1 + 2* readily available;
- AllTinker for the [W.C.A.T. overhaul](https://alltinker.itch.io/wcat), whose
  fixes and analysis of the DOS release have been valuable references;
- the [WCDX project](https://github.com/Bekenn/wcdx) for its pioneering
  compatibility work on the *Kilrathi Saga* release;
- L@Zar0 and darkpadawan for the Spanish translation v1.1; its
  [original terms](translations/upstream/Leeme.txt) specify GPLv3 with an additional
  no-charge condition. [Provenance](translations/provenance.json) records the import;
- WingLoader v0.91 for the initial associations between dialogue and recording filenames;
- [Greg14](https://www.wcnews.com/chatzone/members/greg14.11738/) for the French
  translation, adapted with permission; [provenance](translations/fr/provenance.json);
- Aaron Giles for the [DREAMM emulator](https://dreamm.aarongiles.com/), used
  to run and study the original release, and
  [ymfm](https://github.com/aaronsgiles/ymfm), which powers the SDL2 port's
  AdLib emulation;
- the [Munt project](https://github.com/munt/munt), whose libmt32emu
  (LGPL-2.1 or later) emulates the Roland MT-32 and CM-32L;
- Trov for the [double-resolution cockpit font](third_party/double-resolution-cockpit-font/README.md)
  (CC BY 4.0) that the hi-res HUD shows cockpit text in; and
- DaisenryakuFan for providing very advanced source reconstructions for the DOS
  releases of several *Wing Commander* titles.

## License

See [LICENSE](LICENSE). OpenAI Codex and Anthropic Claude were used during the
reconstruction.
