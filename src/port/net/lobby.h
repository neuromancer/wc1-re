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
/* A room code the browser pages show as a link: "WC1-" and four digits. */
void SdlNetLobbyNewCode(char *code, size_t size);

/* The pages' public lobby, where pilots who do not know each other meet:
 * its chat, the room advertised, and "Join open game". */
#define SDL_NET_HALL_SENT 0
#define SDL_NET_HALL_OUT (-1)
#define SDL_NET_HALL_WAIT (-2)
#define SDL_NET_HALL_RULES (-3)
#define SDL_NET_HALL_NO_ROOM (-4)
/* Blocks until in; 0 with SdlNetHallError's reason. */
int SdlNetHallEnter(const char *name);
const char *SdlNetHallError(void);
int SdlNetHallIn(void);
void SdlNetHallLeave(void);
int SdlNetHallPilots(void);
/* A line in the lobby: SDL_NET_HALL_SENT, or why not. */
int SdlNetHallSay(const char *text);
int SdlNetHallTakeLine(char *line, size_t size);
/* Says this pilot's room, its mission and its free seats. */
int SdlNetHallAdvertise(void);
/* Keeps the room offered to those who look for an open game. */
void SdlNetHallPoll(void);
void SdlNetHallAskRooms(void);
/* An open WC1 room: 1 with one, 0 while answers may come, -1 when over. */
int SdlNetHallTakeRoom(char *code, size_t size, int *freeSeats);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_NET_LOBBY_H */
