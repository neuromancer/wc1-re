/* What the network files share among themselves: the streams, the wire
 * helpers and the session's state as the hooks see it. */
#ifndef SDL_PORT_NET_INTERNAL_H
#define SDL_PORT_NET_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "net/wc1.pb.h"

/* The protocol rev this build speaks (Connect.protocol, Game.protocol). */
#define NET_PROTOCOL 2

#define NET_ROLE_NONE 0
#define NET_ROLE_SERVER 1
#define NET_ROLE_CLIENT 2

#define NET_SHIP_SLOTS 10
#define NET_INVALID_SLOT (-1)

#define NET_CAT_GAME 0
#define NET_CAT_CHAT 1

#define NET_ROCKS_OFF 0
#define NET_ROCKS_ON 1
#define NET_ROCKS_SOFT 2

#define NET_MODE_LOW 1
#define NET_MODE_HIGH 2

/* transport.c */
typedef struct NetStream NetStream;
typedef struct NetListener NetListener;

void SdlNetLog(int level, const char *format, ...);
double SdlNetNowMs(void);
NetListener *SdlNetListenTcp(const char *port);
NetStream *SdlNetAccept(NetListener *listener);
void SdlNetCloseListener(NetListener *listener);
int SdlNetListenerSeats(NetListener *listener);
NetStream *SdlNetConnectTcp(const char *host, const char *port);
NetListener *SdlNetJoinRoom(const char *room, int *isHost);
NetStream *SdlNetOpenRoomHost(NetListener *room, int timeoutMs);
int SdlNetSend(NetStream *stream, const wcnet_NetworkMessage *msg);
int SdlNetSendBestEffort(NetStream *stream, const wcnet_NetworkMessage *msg);
int SdlNetPoll(NetStream *stream, int category, wcnet_NetworkMessage *msg);
int SdlNetPollBestEffort(NetStream *stream, wcnet_NetworkMessage *msg);
void SdlNetWait(NetStream *stream, int ms);
int SdlNetStreamOpen(const NetStream *stream);
int SdlNetStreamSeat(const NetStream *stream);
void SdlNetCloseStream(NetStream *stream);
void SdlNetFreeMessage(wcnet_NetworkMessage *msg);

/* wire.c: the game's state as the wire carries it, in WC.EXE's units. */
typedef struct NetHealth {
    short shield[2];
    short shieldMax[2];
    short armor[4];
    short damagePoints;
    unsigned char coreHp;
    unsigned char hullCounter;
    unsigned char pilot;
    unsigned char gunDamage;
    unsigned char engineFlag;
    short gunEnergy;
} NetHealth;

/* A ShipHealth's arrays, which nanopb keeps behind pointers. */
typedef struct NetHealthStore {
    int32_t values[8];
} NetHealthStore;

typedef struct NetGunStore {
    pb_size_t size;
    pb_byte_t bytes[16];
} NetGunStore;

#define NET_TREE_SIZE 152
#define NET_DOS_GUN_SIZE 5

void SdlNetReadLocation(int slot, wcnet_Location *loc);
void SdlNetWriteLocation(const wcnet_Location *loc, int slot);
void SdlNetReadHealth(int slot, NetHealth *health);
void SdlNetWriteHealth(int slot, const NetHealth *health, int keepPilot);
int SdlNetParseHealth(const wcnet_ShipHealth *wire, NetHealth *health);
void SdlNetFillHealth(wcnet_ShipHealth *wire, NetHealthStore *store, const NetHealth *health);
void SdlNetBindHealth(wcnet_ShipHealth *wire, NetHealthStore *store);
void SdlNetReadGun(int slot, int gun, NetGunStore *store, int *guns);
void SdlNetWriteGun(int slot, int gun, const pb_bytes_array_t *record, int guns);
void SdlNetReadTree(unsigned char tree[NET_TREE_SIZE]);
void SdlNetWriteTree(const pb_bytes_array_t *tree);
int SdlNetObjectiveCount(void);
void SdlNetReadObjectiveFlags(unsigned char *flags, int *count);
void SdlNetWriteObjectiveFlags(const pb_bytes_array_t *flags, int merge);
pb_bytes_array_t *SdlNetBytes(const void *data, size_t size);

/* link.c: a link's round trip and frame rates (dosbox3d's LinkMonitor). */
#define NET_LINK_RING 512
#define NET_LINK_SAMPLES 4096
#define NET_LINK_SPIKES 256
#define NET_LINK_SECONDS 64

typedef struct NetLink {
    uint64_t sentNo[NET_LINK_RING];
    double sentAt[NET_LINK_RING];
    unsigned char sentValid[NET_LINK_RING];
    struct {
        double at;
        double rtt;
    } samples[NET_LINK_SAMPLES];
    int sampleHead;
    int sampleCount;
    double spikes[NET_LINK_SPIKES];
    int spikeCount;
    int spikeOpen;
    struct {
        double at;
        int theirs;
        int ours;
    } seconds[NET_LINK_SECONDS];
    int secondCount;
    double rtt;
    double quietUntil;
    double aliveAt;
} NetLink;

void SdlNetLinkReset(NetLink *link);
void SdlNetLinkQuiet(NetLink *link, double now, double forMs);
void SdlNetLinkSent(NetLink *link, uint64_t frame, double now);
void SdlNetLinkAcked(NetLink *link, uint64_t frame, double heldMs, double now);
void SdlNetLinkSecond(NetLink *link, double now, int theirFps, int ourFps);
double SdlNetLinkCeiling(const NetLink *link, double now, double sinceMs);
int SdlNetLinkWantsHigh(const NetLink *link, double now, int hostWaited);
int SdlNetLinkCalm(const NetLink *link, double now);

/* session.c: what the hooks and replays ask of the session. */
int SdlNetRole(void);
int SdlNetActive(void);
int SdlNetInFlight(void);
int SdlNetBeforeFirstFrame(void);
int SdlNetReplaying(void);
void SdlNetSetReplaying(int replaying);
int SdlNetRocksMode(void);
int SdlNetWingBumpsHarmless(void);
int SdlNetOwnNet(void);
int SdlNetKeepNearKm(void);
int SdlNetToLocal(int net);
int SdlNetToNet(int slot);
void SdlNetRecordSpawn(int net, int slot);
void SdlNetRecordDespawn(int net);
void SdlNetUnmapLocal(int slot);
int SdlNetIsRemotePlayerSlot(int slot);
int SdlNetIsPlayerSlot(int slot);
wcnet_Event *SdlNetQueueEvent(NetHealthStore **health, NetGunStore **gun);
int SdlNetQueuedEventCount(void);
wcnet_Event *SdlNetQueuedEvent(int index, NetHealthStore **health);
void SdlNetOnSpawned(const wcnet_Spawn *spawn);
void SdlNetOnDespawned(int net);
int SdlNetMissionShipLeftOut(int missionShip);
void SdlNetFlushNow(void);
void SdlNetQuietLinks(void);
void SdlNetQueuePredictedFire(uint32_t seq, int missileSlot);
int SdlNetTakeEcho(uint32_t seq, int *missileSlot);
void SdlNetMarkPredictedMissile(int slot);
int SdlNetTakePredictedMissile(int slot);
int SdlNetIsPredictedMissile(int slot);
void SdlNetSetHostBodyPilot(int slot);

/* hooks.c */
int SdlNetSpawnAgain(int missionShip, int navPoint);
void SdlNetFrameRules(const char *callsign);
int SdlNetApplyingReport(void);
void SdlNetSetApplyingReport(int applying);
void SdlNetShowChat(const char *callsign, const char *text, int shipId);

/* lobby.c: the room's handle, for the session's streams. */
void *SdlNetLobbyRoom(void);

/* replay.c */
void SdlNetReplayEvent(const wcnet_Event *event, int fromClient);
void SdlNetResetReplays(void);
int SdlNetHoldingExplosions(void);
int SdlNetLoadingShipTypes(void);
int SdlNetCinematic(void);
int SdlNetIsField(int missionShip);
int SdlNetTopLevelParent(int obj);
int SdlNetShipBehind(int obj);
int SdlNetFreeTemporarySlots(void);
int SdlNetFireGun(int shooter, int gun, int *result);
void SdlNetQueueFire(int shooter, int gun, int missile, int hasSeq, uint32_t seq,
                     const NetGunStore *record, int guns, int target);
void SdlNetApplyRocks(int mode);

#endif /* SDL_PORT_NET_INTERNAL_H */
