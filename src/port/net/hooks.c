/* The session's word on the game's own calls, as dosbox3d's hooks give it:
 * the host owns the NPCs and their spawns, removals, AI and damage; each
 * human owns their own ship's damage. A hook that returns 1 has handled the
 * call, and the game returns *result instead of running it. */
#include "wc1.h"
#include "net/net.h"
#include "net/net_internal.h"

#include <math.h>
#include <SDL.h>
#include <string.h>

#define NET_FAR_KM 16000

static int bNetPassThrough;
static int bNetSpawnAgain;
static int bNetApplyingReport;
static uint32_t nNetNextFireSeq;

int SdlNetApplyingReport(void)
{
    return bNetApplyingReport;
}

void SdlNetSetApplyingReport(int applying)
{
    bNetApplyingReport = applying;
}

/* The next call of a hooked function runs as the game's own. */
static int NetPassThrough(void)
{
    if (!bNetPassThrough)
        return 0;
    bNetPassThrough = 0;
    return 1;
}

static int NetHooked(void)
{
    return SdlNetActive() && SdlNetInFlight() && nTrainSimActive == 0;
}

static int NetInUse(int slot)
{
    return slot >= 0 && slot < SPACE_OBJECT_COUNT && aeObjectClass[slot] != OBJECT_CLASS_NULL;
}

/* A rock, a mine or a mine's blast of this machine's own. */
static int NetLocalHazard(int source)
{
    int parent = SdlNetTopLevelParent(source);

    return parent >= NET_SHIP_SLOTS && parent <= 0x3c && NetInUse(parent);
}

static int NetOwnBolt(int source)
{
    return NetInUse(source) && aeObjectClass[source] == OBJECT_CLASS_PROJECTILE &&
           SdlNetTopLevelParent(source) == 0;
}

static void NetReportHit(int victim, short damage, const FixedVector *direction, int ourGuns)
{
    wcnet_Event *event;
    int net = SdlNetToNet(victim);

    if (net < 0)
        return;
    event = SdlNetQueueEvent(NULL, NULL);
    if (event == NULL)
        return;
    event->has_damage = true;
    event->damage.has_ship_id = true;
    event->damage.ship_id = (uint32_t)net;
    event->damage.has_quantity = true;
    event->damage.quantity = (uint32_t)(unsigned short)damage;
    if (ourGuns) {
        event->damage.has_shooter = true;
        event->damage.shooter = (uint32_t)SdlNetOwnNet();
    }
    event->damage.has_pos = true;
    event->damage.pos.x = direction->x;
    event->damage.pos.y = direction->y;
    event->damage.pos.z = direction->z;
}

int SdlNetDamage(short attacker, short victim, short *damage, const FixedVector *direction,
                 int *result)
{
    int index;
    int shooter;
    wcnet_Event *event;
    NetHealthStore *store;
    NetHealth health;

    if (NetPassThrough())
        return 0;
    /* Soft rocks barely scratch a player's own ship. */
    if (victim == 0 && attacker >= 0 && NetInUse(attacker) &&
        aeObjectClass[attacker] == OBJECT_CLASS_ASTEROID && SdlNetSessionRunning() &&
        SdlNetRocksMode() == NET_ROCKS_SOFT) {
        int soft = *damage / 16;

        *damage = (short)(soft < 1 ? 1 : soft > 80 ? 80 : soft);
    }
    if (!NetHooked())
        return 0;
    if (SdlNetWingBumpsHarmless() && attacker >= 0 && NetInUse(attacker) &&
        aeObjectClass[attacker] >= OBJECT_CLASS_SHIP && SdlNetIsPlayerSlot(attacker) &&
        SdlNetIsPlayerSlot(victim)) {
        *result = 0;
        return 1;
    }
    /* No machine damages another human's ship. */
    if (SdlNetIsRemotePlayerSlot(victim)) {
        *result = 0;
        return 1;
    }
    if (SdlNetReplaying() && !bNetApplyingReport)
        return 0;
    if (victim == 0 || victim < 0 || victim >= NET_SHIP_SLOTS)
        return 0;
    if (SdlNetRole() == NET_ROLE_CLIENT) {
        if (*damage != 0 && NetInUse(victim) && aeObjectClass[victim] >= OBJECT_CLASS_SHIP) {
            if (attacker >= 0 && NetLocalHazard(attacker))
                NetReportHit(victim, *damage, direction, 0);
            else if (attacker >= 0 && NetOwnBolt(attacker))
                NetReportHit(victim, *damage, direction, 1);
        }
        *result = 0;
        return 1;
    }
    /* The host: a wingman's bolt here is for show, the wingman reports its
     * own hits. */
    if (!bNetApplyingReport && attacker >= 0 && NetInUse(attacker) &&
        aeObjectClass[attacker] == OBJECT_CLASS_PROJECTILE &&
        SdlNetIsRemotePlayerSlot(SdlNetTopLevelParent(attacker))) {
        *result = 0;
        return 1;
    }
    event = SdlNetQueueEvent(NULL, NULL);
    if (event == NULL)
        return 0;
    index = SdlNetQueuedEventCount() - 1;
    event->has_damage = true;
    event->damage.has_ship_id = true;
    event->damage.ship_id = (uint32_t)victim;
    shooter = attacker >= 0 ? SdlNetShipBehind(attacker) : -1;
    if (shooter >= 0) {
        event->damage.has_shooter = true;
        event->damage.shooter = (uint32_t)shooter;
    }
    event->damage.has_quantity = true;
    event->damage.quantity = (uint32_t)(unsigned short)*damage;
    event->damage.has_pos = true;
    event->damage.pos.x = direction->x;
    event->damage.pos.y = direction->y;
    event->damage.pos.z = direction->z;
    bNetPassThrough = 1;
    *result = inflict_damage(attacker, victim, *damage, direction);
    bNetPassThrough = 0;
    /* The victim's state just after the hit: the protocol's rev 2. */
    event = SdlNetQueuedEvent(index, &store);
    if (event != NULL && NetInUse(victim)) {
        SdlNetReadHealth(victim, &health);
        event->damage.has_result = true;
        SdlNetFillHealth(&event->damage.result, store, &health);
    }
    return 1;
}

static void NetQueueDespawn(int victim, int attacker, int exploded)
{
    wcnet_Event *event = SdlNetQueueEvent(NULL, NULL);
    int shooter;

    if (event == NULL)
        return;
    event->has_despawn = true;
    event->despawn.has_ship_id = true;
    event->despawn.ship_id = (uint32_t)victim;
    if (exploded) {
        event->despawn.has_explode = true;
        event->despawn.explode = 1;
        event->despawn.has_destroyed = true;
        event->despawn.destroyed = true;
        shooter = attacker >= 0 ? SdlNetShipBehind(attacker) : -1;
        if (shooter >= 0) {
            event->despawn.has_shooter = true;
            event->despawn.shooter = (uint32_t)shooter;
        }
    }
}

int SdlNetExplode(short attacker, short victim, int *result)
{
    if (NetPassThrough() || !NetHooked())
        return 0;
    if (victim < 0 || victim >= NET_SHIP_SLOTS || !NetInUse(victim))
        return 0;
    if (SdlNetIsRemotePlayerSlot(victim) || SdlNetHoldingExplosions()) {
        *result = 0;
        return 1;
    }
    if (SdlNetReplaying() || victim == 0)
        return 0;
    if (SdlNetRole() == NET_ROLE_CLIENT) {
        if (SdlNetBeforeFirstFrame())
            return 0;
        if (SdlNetIsPredictedMissile(victim)) {
            SdlNetUnmapLocal(victim);
            return 0;
        }
        *result = 0;
        return 1;
    }
    /* The host's roll decides; only a ship actually destroyed goes out. */
    bNetPassThrough = 1;
    *result = explode(attacker, victim);
    bNetPassThrough = 0;
    if (*result == 1)
        NetQueueDespawn(victim, attacker, 1);
    return 1;
}

int SdlNetRemoveObject(short obj)
{
    if (!NetHooked() || obj < 0 || obj >= NET_SHIP_SLOTS || !NetInUse(obj))
        return 0;
    if (SdlNetIsRemotePlayerSlot(obj))
        return 1;
    if (SdlNetReplaying() || obj == 0)
        return 0;
    if (SdlNetRole() == NET_ROLE_CLIENT) {
        if (SdlNetBeforeFirstFrame())
            return 0;
        if (SdlNetTakePredictedMissile(obj)) {
            SdlNetUnmapLocal(obj);
            return 0;
        }
        return 1;
    }
    NetQueueDespawn(obj, -1, 0);
    SdlNetOnDespawned(obj);
    return 0;
}

int SdlNetFireWeapon(short obj, short weapon, int *result)
{
    NetGunStore record;
    int guns;
    int target;
    int missile;

    if (NetPassThrough() || !NetHooked() || SdlNetReplaying())
        return 0;
    if (SdlNetRole() == NET_ROLE_CLIENT) {
        if (obj != 0 || SdlNetCinematic() || SdlNetFreeTemporarySlots() < 5) {
            *result = -1;
            return 1;
        }
    } else if (SdlNetIsRemotePlayerSlot(obj)) {
        *result = -1;
        return 1;
    }
    if (obj < 0 || obj >= NET_SHIP_SLOTS || !NetInUse(obj))
        return 0;
    target = acShipTargetTable[obj];
    SdlNetReadGun(obj, weapon, &record, &guns);
    missile = SdlNetFireGun(obj, weapon, result);
    if (SdlNetRole() == NET_ROLE_CLIENT) {
        uint32_t seq = ++nNetNextFireSeq;

        SdlNetQueuePredictedFire(seq, missile);
        if (missile >= 0)
            SdlNetMarkPredictedMissile(missile);
        SdlNetQueueFire(obj, weapon, -1, 1, seq, &record, guns, target);
        return 1;
    }
    SdlNetQueueFire(obj, weapon, missile, 0, 0, &record, guns, target);
    return 1;
}

int SdlNetInitShip(short missionShip, short navPoint, short *result)
{
    wcnet_Event *event;
    int slot;

    if (NetPassThrough())
        return 0;
    if (SdlNetIsField(missionShip)) {
        if (SdlNetSessionRunning() && SdlNetRocksMode() == NET_ROCKS_OFF) {
            *result = -1;
            return 1;
        }
        return 0;
    }
    if (!NetHooked() || SdlNetReplaying() || missionShip < 0)
        return 0;
    if (SdlNetRole() == NET_ROLE_CLIENT || SdlNetMissionShipLeftOut(missionShip)) {
        *result = -1;
        return 1;
    }
    bNetPassThrough = 1;
    slot = init_ship(missionShip, navPoint);
    bNetPassThrough = 0;
    *result = (short)slot;
    event = SdlNetQueueEvent(NULL, NULL);
    if (event == NULL)
        return 1;
    event->has_spawn = true;
    event->spawn.has_mission_ship_id = true;
    event->spawn.mission_ship_id = (uint32_t)missionShip;
    event->spawn.has_situation_id = true;
    event->spawn.situation_id = (uint32_t)navPoint;
    if (bNetSpawnAgain) {
        event->spawn.has_again = true;
        event->spawn.again = true;
    }
    if (slot >= 1 && slot < NET_SHIP_SLOTS && NetInUse(slot)) {
        event->spawn.has_ship_id = true;
        event->spawn.ship_id = (uint32_t)slot;
        SdlNetOnSpawned(&event->spawn);
    }
    return 1;
}

/* A second ship of a mission ship already flying, a seat for a third pilot:
 * the game refuses one it finds in its table, so its entries are hidden. */
int SdlNetSpawnAgain(int missionShip, int navPoint)
{
    short hidden[NET_SHIP_SLOTS];
    int slot;
    int i;

    for (i = 0; i < NET_SHIP_SLOTS; i++) {
        hidden[i] = nShipMissionIndices[i];
        if (NetInUse(i) && nShipMissionIndices[i] == missionShip)
            nShipMissionIndices[i] = -1;
    }
    bNetSpawnAgain = 1;
    slot = init_ship((short)missionShip, (short)navPoint);
    bNetSpawnAgain = 0;
    for (i = 0; i < NET_SHIP_SLOTS; i++)
        if (i != slot && nShipMissionIndices[i] == -1 && hidden[i] != -1)
            nShipMissionIndices[i] = hidden[i];
    return slot;
}

/* A wingman keeps the ship types its live ships need: a nav point's setup
 * here would otherwise drop the shapes of ships the host still has. */
int SdlNetSkipSphereShapes(const MissionNavPoint *navPoint)
{
    int entry;

    if (!NetHooked() || SdlNetRole() != NET_ROLE_CLIENT || SdlNetLoadingShipTypes())
        return 0;
    for (entry = 1; entry < 3; entry++) {
        int type = aObjectResourceSlotsArray[entry].type;
        int slot;

        if (type == -1 || navPoint->preloadObjectTypes[0] == (enum ObjectType)type ||
            navPoint->preloadObjectTypes[1] == (enum ObjectType)type)
            continue;
        for (slot = 0; slot < NET_SHIP_SLOTS; slot++) {
            int ms = nShipMissionIndices[slot];

            if (NetInUse(slot) && aeObjectClass[slot] >= OBJECT_CLASS_SHIP && ms >= 0 &&
                ms < MISSION_SHIP_STORAGE_COUNT && !SdlNetIsField(ms) &&
                (int)aMissionShips[ms].type == type)
                return 1;
        }
    }
    return 0;
}

/* A human's ship is flown by its human alone. */
int SdlNetSkipIntelligence(short obj)
{
    return NetHooked() && SdlNetRole() == NET_ROLE_SERVER && SdlNetIsRemotePlayerSlot(obj);
}

/* A wingman's ships take their set speed from the host. */
int SdlNetSkipApproachSpeed(short ship)
{
    if (!NetHooked())
        return 0;
    return SdlNetRole() == NET_ROLE_CLIENT || SdlNetIsRemotePlayerSlot(ship);
}

static int NetEnemy(int slot)
{
    return slot > 0 && slot < NET_SHIP_SLOTS && NetInUse(slot) &&
           aeObjectClass[slot] >= OBJECT_CLASS_SHIP && !SdlNetIsRemotePlayerSlot(slot) &&
           aeShipSide[slot] != aeShipSide[0];
}

static double NetKmBetween(int a, int b)
{
    double dx = (double)aShipPositionsArray[a].x - aShipPositionsArray[b].x;
    double dy = (double)aShipPositionsArray[a].y - aShipPositionsArray[b].y;
    double dz = (double)aShipPositionsArray[a].z - aShipPositionsArray[b].z;

    return sqrt(dx * dx + dy * dy + dz * dz) / 256.0;
}

static double NetNearestHumanKm(int obj, int *human)
{
    double best = 1e30;
    int slot;

    *human = -1;
    for (slot = 0; slot < NET_SHIP_SLOTS; slot++) {
        double km;

        if (!NetInUse(slot) || !SdlNetIsPlayerSlot(slot))
            continue;
        km = NetKmBetween(obj, slot);
        if (km < best) {
            best = km;
            *human = slot;
        }
    }
    return best;
}

/* The host keeps the one far enemy nearest a wingman, which the game would
 * remove for being far from the host's own ship. */
int SdlNetKeepFarShip(short obj)
{
    double keep;
    double near;
    int human;
    int other;

    if (!NetHooked() || SdlNetRole() != NET_ROLE_SERVER)
        return 0;
    keep = SdlNetKeepNearKm();
    if (keep <= 0 || !NetEnemy(obj))
        return 0;
    near = NetNearestHumanKm(obj, &human);
    if (near > keep)
        return 0;
    for (other = 1; other < NET_SHIP_SLOTS; other++) {
        double otherNear;
        int otherHuman;

        if (other == obj || !NetEnemy(other) || NetKmBetween(other, 0) <= NET_FAR_KM)
            continue;
        otherNear = NetNearestHumanKm(other, &otherHuman);
        if (otherNear <= keep && (otherNear < near || (otherNear == near && other < obj)))
            return 0;
    }
    return 1;
}

/* The game's own lines from a human's ship are not shown. */
int SdlNetSkipCommMessage(short obj)
{
    return NetHooked() && SdlNetRole() == NET_ROLE_CLIENT && SdlNetIsRemotePlayerSlot(obj);
}

/* Only the host engages the autopilot. */
int SdlNetAutopilotAllowed(void)
{
    return !NetHooked() || SdlNetRole() != NET_ROLE_CLIENT;
}

void SdlNetAutopilotBegin(int view, int obj, short frames)
{
    wcnet_Event *event;

    if (!NetHooked() || SdlNetRole() != NET_ROLE_SERVER || SdlNetReplaying())
        return;
    event = SdlNetQueueEvent(NULL, NULL);
    if (event == NULL)
        return;
    event->has_autopiloting = true;
    event->autopiloting.has_cam_ship_type = true;
    event->autopiloting.cam_ship_type = (uint32_t)view;
    event->autopiloting.has_cam_mode = true;
    event->autopiloting.cam_mode = (uint32_t)obj;
    event->autopiloting.has_duration = true;
    event->autopiloting.duration = (uint32_t)frames;
    SdlNetFlushNow();
    SdlNetQuietLinks();
}

void SdlNetAutopilotFinished(void)
{
    wcnet_Event *event;

    if (!NetHooked() || SdlNetRole() != NET_ROLE_SERVER)
        return;
    event = SdlNetQueueEvent(NULL, NULL);
    if (event == NULL)
        return;
    event->has_autopiloting = true;
    event->autopiloting.has_finish_camera = true;
    event->autopiloting.finish_camera = true;
    SdlNetFlushNow();
    SdlNetQuietLinks();
}

/* WCCAPHULL, 1 to 10, multiplies capital ships' hulls, as in dosbox3d: on
 * every machine of a game alike, since it does not travel. */
static int nNetCapHull = -1;
static short asNetOriginalHull[OBJECT_TYPE_COUNT];
static unsigned char abNetHullSaved[OBJECT_TYPE_COUNT];

static int NetCapHull(void)
{
    if (nNetCapHull < 0) {
        const char *env = SDL_getenv("WCCAPHULL");

        nNetCapHull = env != NULL ? SDL_atoi(env) : 1;
        if (nNetCapHull < 1 || nNetCapHull > 10)
            nNetCapHull = 1;
    }
    return nNetCapHull;
}

static void NetCapHullTick(void)
{
    int slot;
    int factor = NetCapHull();

    if (factor == 1)
        return;
    for (slot = 0; slot < NET_SHIP_SLOTS; slot++) {
        int type;
        int hull;

        if (!NetInUse(slot) || aeObjectClass[slot] != OBJECT_CLASS_CAPITAL_SHIP)
            continue;
        type = (int)aeObjectTypeList[slot];
        if (type < 0 || type >= OBJECT_TYPE_COUNT)
            continue;
        if (!abNetHullSaved[type]) {
            asNetOriginalHull[type] = aObjectTypeData[type].damageCapacity;
            abNetHullSaved[type] = 1;
        }
        hull = asNetOriginalHull[type] * factor;
        aObjectTypeData[type].damageCapacity = (short)(hull > 0x7fff ? 0x7fff : hull);
    }
}

/* A capital ship's wreck burns as long as its own hull says. */
short SdlNetWreckTime(int type, short time)
{
    if (type < 0 || type >= OBJECT_TYPE_COUNT || !abNetHullSaved[type])
        return time;
    return (short)((asNetOriginalHull[type] >> 2) + 8);
}

/* At every frame top: a callsign with CHEAT in it flies invulnerable (on its
 * own machine), and capital ships take WCCAPHULL. */
void SdlNetFrameRules(const char *callsign)
{
    static int cheat = -1;

    if (cheat < 0 && callsign != NULL) {
        char upper[16];
        int i;

        for (i = 0; i < 15 && callsign[i] != '\0'; i++)
            upper[i] = (char)SDL_toupper((unsigned char)callsign[i]);
        upper[i] = '\0';
        cheat = SDL_strstr(upper, "CHEAT") != NULL;
    }
    if (cheat > 0)
        bPlayerVulnerable = 0;
    NetCapHullTick();
}

/* In a shared game the carrier is landed on from astern, as in WC.EXE. */
int SdlNetLandingFacing(void)
{
    return SdlNetSessionRunning();
}

/* shipId -1: a line of the room's lobby, logged there already. */
void SdlNetShowChat(const char *callsign, const char *text, int shipId)
{
    static char line[0x60];

    if (callsign != NULL && strlen(callsign) > 1 && strcmp(callsign, "BLUEHAIR") != 0)
        SDL_snprintf(line, sizeof(line), "%s: %s", callsign, text);
    else
        SDL_snprintf(line, sizeof(line), "%s", text);
    if (shipId >= 0)
        SdlNetLog(1, "chat: %s", line);
    if (SdlNetInFlight())
        SetHudMessageText(line, 0x50, 0x50);
}
