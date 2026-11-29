/* Co-op over the network, wire-compatible with dosbox3d's WC1 multiplayer:
 * what the original files call. Without a session every call leaves the
 * game to itself. */
#ifndef SDL_PORT_NET_H
#define SDL_PORT_NET_H

#ifdef __cplusplus
extern "C" {
#endif

struct FixedVector;
struct MissionNavPoint;
union SDL_Event;

/* The session and its points in the game's flow (session.c). */
void SdlNetQuit(void);
int SdlNetSessionRunning(void);
int SdlNetDirectMission(int *series, int *mission);
int SdlNetFlyDirectMission(int campaign);
int SdlNetBarracks(void);
void SdlNetMissionStarting(void);
void SdlNetFrameTop(void);
void SdlNetStatusCheck(void);
void SdlNetMissionEnded(void);
void SdlNetVictoryCalc(void);
long SdlNetFrameInterval(long interval);
void SdlNetTick(void);
void SdlNetSendChat(const char *text);
void SdlNetSetRocks(int mode);
void SdlNetSetWingBumps(int harmless);
void SdlNetSetMode(int mode);

/* The chat line in flight (chat.c). */
int SdlNetChatEvent(const union SDL_Event *event);
void SdlNetNotice(const char *text);

/* The hooks (hooks.c). A nonzero return has handled the call. */
int SdlNetDamage(short attacker, short victim, short *damage,
                 const struct FixedVector *direction, int *result);
int SdlNetExplode(short attacker, short victim, int *result);
int SdlNetOutcomeDecided(void);
int SdlNetRemoveObject(short obj);
int SdlNetFireWeapon(short obj, short weapon, int *result);
int SdlNetInitShip(short missionShip, short navPoint, short *result);
int SdlNetSkipSphereShapes(const struct MissionNavPoint *navPoint);
int SdlNetSkipIntelligence(short obj);
int SdlNetSkipApproachSpeed(short ship);
int SdlNetKeepFarShip(short obj);
int SdlNetSkipCommMessage(short obj);
int SdlNetAutopilotAllowed(void);
void SdlNetAutopilotBegin(int view, int obj, short frames);
void SdlNetAutopilotFinished(void);
int SdlNetLandingFacing(void);
short SdlNetWreckTime(int type, short time);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_NET_H */
