/* A lobbylink room before and around the game, as dosbox3d's page has one:
 * who is in it, a chat, and the host's word to fly. The page's own lobby
 * messages carry it, so browser players and port players share it. */
#ifndef SDL_PORT_NET_LOBBY_H
#define SDL_PORT_NET_LOBBY_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SDL_NET_LOBBY_SEATS 8

typedef struct SdlNetLobbySeat {
    int present;
    int self;
    int flying;
    char name[32];
} SdlNetLobbySeat;

/* 1 when this build has rooms. */
int SdlNetLobbyAvailable(void);
/* Joins the room (blocking for the lobby server's answer); 0 with
 * SdlNetLobbyError's reason. The room stays joined until the program ends
 * or SdlNetLobbyLeave. */
int SdlNetLobbyJoin(const char *room, const char *name);
const char *SdlNetLobbyError(void);
int SdlNetLobbyJoined(void);
int SdlNetLobbyIsHost(void);
void SdlNetLobbyLeave(void);
/* Reads the room's lobby messages and says hello to newcomers. */
void SdlNetLobbyPoll(void);
/* The room's seats, as many as the room has (at most max). */
int SdlNetLobbySeats(SdlNetLobbySeat *seats, int max);
/* The next line for the room's chat window: chat and arrivals. */
int SdlNetLobbyTakeLine(char *line, size_t size);
void SdlNetLobbySay(const char *text);
/* The host's mission: series from 1 and mission from 0, or series 0 for the
 * campaign from the barracks. */
void SdlNetLobbySetMission(int series, int mission);
/* The host: tells the room its game is starting. */
void SdlNetLobbyStart(void);
/* A guest: 1 once the host started, with its mission (series 0: from the
 * barracks). */
int SdlNetLobbyStarted(int *series, int *mission);
void SdlNetLobbySetFlying(int flying);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_NET_LOBBY_H */
