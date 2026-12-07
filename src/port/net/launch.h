/* The co-op game a launch plays, as the launcher and the command line
 * choose it: alone, in a room, hosting or joining a host. The session reads
 * its settings from the environment; wc1-re-mp's net/launch.c sets them,
 * none.c refuses them. */
#ifndef SDL_PORT_NET_LAUNCH_H
#define SDL_PORT_NET_LAUNCH_H

#ifdef __cplusplus
extern "C" {
#endif

/* How a launch plays: alone, or co-op with dosbox3d's multiplayer. */
enum SdlLauncherNetMode {
    SDL_LAUNCHER_NET_ALONE = 0,
    SDL_LAUNCHER_NET_ROOM = 1, /* Meet in a lobbylink room. */
    SDL_LAUNCHER_NET_HOST = 2, /* Host over TCP. */
    SDL_LAUNCHER_NET_JOIN = 3  /* Join a TCP host. */
};

#define SDL_LAUNCHER_NET_WHERE_CAPACITY 256
/* 13 characters, as a pilot's callsign. */
#define SDL_LAUNCHER_NET_CALLSIGN_CAPACITY 14
/* A game's password: 64 characters, as dosbox3d takes. */
#define SDL_LAUNCHER_NET_PASSWORD_CAPACITY 65

struct SdlLauncherOptions;

/* --room=, --join=, --host-game, --callsign=, --password= and --pause-forever:
 * 1 when ARGUMENT is one of them, -1 when its value is invalid (said on
 * stderr), 0 when it is none. */
int SdlNetLauncherArgument(const char *argument, struct SdlLauncherOptions *options);

/* The environment for the co-op game OPTIONS chose; 0 when its room code or
 * address is invalid (said on stderr). */
int SdlNetApplyLauncherOptions(const struct SdlLauncherOptions *options);

#ifdef __cplusplus
}
#endif

#endif
