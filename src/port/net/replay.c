/* Events from the other side, played into this machine's game as dosbox3d
 * plays them: spawns, shots, hits, removals and the autopilot's fly-by. */
#include "wc1.h"
#include "net/net.h"
#include "net/net_internal.h"

#include <string.h>

static int bNetHoldExplosions;
static int bNetLoadingShipTypes;
static int bNetCinematic;
static int bNetDecided;

int SdlNetHoldingExplosions(void)
{
    return bNetHoldExplosions;
}

int SdlNetLoadingShipTypes(void)
{
    return bNetLoadingShipTypes;
}

int SdlNetCinematic(void)
{
    return bNetCinematic;
}

int SdlNetOutcomeDecided(void)
{
    return bNetDecided;
}

void SdlNetResetReplays(void)
{
    bNetHoldExplosions = 0;
    bNetLoadingShipTypes = 0;
    bNetCinematic = 0;
    bNetDecided = 0;
}

static int NetInUse(int slot)
{
    return slot >= 0 && slot < SPACE_OBJECT_COUNT && aeObjectClass[slot] != OBJECT_CLASS_NULL;
}

int SdlNetIsField(int missionShip)
{
    enum ObjectType type;

    if (missionShip < 0 || missionShip >= MISSION_SHIP_STORAGE_COUNT)
        return 0;
    type = aMissionShips[missionShip].type;
    return type == OBJECT_TYPE_ASTEROID_FIELD || type == OBJECT_TYPE_MINE_FIELD;
}

int SdlNetTopLevelParent(int obj)
{
    if (obj < 0 || obj >= SPACE_OBJECT_COUNT)
        return -1;
    return the_creator((short)obj);
}

/* The network id of the ship behind a hit or a kill: a missile's or a bolt's
 * owner; none for a rock or a mine. */
int SdlNetShipBehind(int obj)
{
    int parent = SdlNetTopLevelParent(obj);

    if (parent < 0 || parent >= NET_SHIP_SLOTS)
        return -1;
    return SdlNetToNet(parent);
}

int SdlNetFreeTemporarySlots(void)
{
    int slot;
    int free = 0;

    for (slot = 10; slot <= 0x3c; slot++)
        if (aeObjectClass[slot] == OBJECT_CLASS_NULL)
            free++;
    return free;
}

/* A bolt of that ship still flying, so that a replayed hit sounds as one. */
static int NetFindBoltOf(int ship)
{
    int slot;

    for (slot = 10; slot <= 0x3c; slot++)
        if (aeObjectClass[slot] == OBJECT_CLASS_PROJECTILE && acObjOwnersTable[slot] == ship)
            return slot;
    return -1;
}

static int NetTypeLoaded(int type)
{
    int i;

    for (i = 0; i < 4; i++)
        if (aObjectResourceSlotsArray[i].type == (signed char)type)
            return 1;
    return 0;
}

/* Loads the ship types of the nav point record that names a mission ship,
 * before its spawn replays, so that the ship is drawn. */
static void NetLoadShipTypes(const wcnet_Spawn *spawn)
{
    int ms = (int)spawn->mission_ship_id;
    int nav = (int)spawn->situation_id;
    int type;
    int k;

    if (ms < 0 || ms >= MISSION_SHIP_STORAGE_COUNT || nav < 0 || nav >= MISSION_NAV_POINT_COUNT ||
        SdlNetIsField(ms))
        return;
    type = (int)aMissionShips[ms].type;
    if (type < 0 || NetTypeLoaded(type))
        return;
    for (k = 0; nav + k < MISSION_NAV_POINT_COUNT; k++) {
        MissionNavPoint *record = &aMissionNavPoints[nav + k];
        int i;

        if (k > 0 && record->type != k + 1 && record->type != -1)
            break;
        for (i = 0; i < 10; i++) {
            if (record->missionShips[i] == ms) {
                bNetLoadingShipTypes = 1;
                new_sphere_shapes(record);
                bNetLoadingShipTypes = 0;
                if (!NetTypeLoaded(type))
                    SdlNetLog(2, "the type of mission ship %d is still not loaded", ms);
                return;
            }
        }
    }
}

static void NetReplaySpawn(const wcnet_Spawn *spawn)
{
    short hidden[NET_SHIP_SLOTS];
    int ms = (int)spawn->mission_ship_id;
    int slot;
    int i;

    if (!spawn->has_mission_ship_id)
        return;
    NetLoadShipTypes(spawn);
    /* A second ship of a mission ship already in a slot: the game refuses one
     * it finds, so its entry is hidden for the call. */
    for (i = 0; i < NET_SHIP_SLOTS; i++) {
        hidden[i] = nShipMissionIndices[i];
        if (spawn->again && NetInUse(i) && nShipMissionIndices[i] == ms)
            nShipMissionIndices[i] = -1;
    }
    SdlNetSetReplaying(1);
    slot = init_ship((short)ms, (short)spawn->situation_id);
    SdlNetSetReplaying(0);
    for (i = 0; i < NET_SHIP_SLOTS; i++)
        if (nShipMissionIndices[i] == -1 && hidden[i] != -1 && i != slot)
            nShipMissionIndices[i] = hidden[i];
    if (slot < 1 || slot >= NET_SHIP_SLOTS || !NetInUse(slot) || !spawn->has_ship_id)
        return;
    SdlNetRecordSpawn((int)spawn->ship_id, slot);
    SdlNetTakePredictedMissile(slot);
    if ((int)spawn->ship_id == SdlNetOwnNet())
        SdlNetSetHostBodyPilot(slot);
    else if (spawn->has_pilot)
        acShipRating[slot] = (signed char)spawn->pilot;
}

static void NetApplyLock(int shooter, const wcnet_WeaponFire *fire)
{
    int target = -1;

    if (fire->has_target) {
        int local = SdlNetToLocal((int)fire->target);

        if (local != NET_INVALID_SLOT && NetInUse(local))
            target = local;
    }
    acShipTargetTable[shooter] = (signed char)target;
}

/* Fires a gun through the game and returns the missile slot it made, or -1. */
int SdlNetFireGun(int shooter, int gun, int *result)
{
    enum ObjectClass before[NET_SHIP_SLOTS];
    int slot;
    int replaying = SdlNetReplaying();

    for (slot = 0; slot < NET_SHIP_SLOTS; slot++)
        before[slot] = aeObjectClass[slot];
    SdlNetSetReplaying(1);
    *result = fire_weapon((short)shooter, (short)gun);
    SdlNetSetReplaying(replaying);
    for (slot = 1; slot < NET_SHIP_SLOTS; slot++)
        if (before[slot] == OBJECT_CLASS_NULL && aeObjectClass[slot] != OBJECT_CLASS_NULL)
            return slot;
    return -1;
}

/* The fire event of a shot this machine's game has just made. */
void SdlNetQueueFire(int shooter, int gun, int missile, int hasSeq, uint32_t seq,
                     const NetGunStore *record, int guns, int target)
{
    NetGunStore *store;
    wcnet_Event *event = SdlNetQueueEvent(NULL, &store);

    if (event == NULL)
        return;
    event->has_fire = true;
    event->fire.has_gun_id = true;
    event->fire.gun_id = (uint32_t)gun;
    event->fire.has_shooter = true;
    event->fire.shooter = (uint32_t)SdlNetToNet(shooter);
    if (missile >= 0 && SdlNetToNet(missile) >= 0) {
        event->fire.has_ship_id = true;
        event->fire.ship_id = (uint32_t)SdlNetToNet(missile);
    }
    if (hasSeq) {
        event->fire.has_client_seq = true;
        event->fire.client_seq = seq;
    }
    if (target >= 0) {
        int net = SdlNetToNet(target);

        if (net >= 0) {
            event->fire.has_target = true;
            event->fire.target = (uint32_t)net;
        }
    }
    *store = *record;
    event->fire.has_guns = true;
    event->fire.guns = (uint32_t)guns;
}

static void NetReplayFire(const wcnet_WeaponFire *fire, int fromClient)
{
    int shooter;
    int gun = (int)fire->gun_id;
    int missile;
    int result;

    if (!fire->has_shooter)
        return;
    shooter = SdlNetToLocal((int)fire->shooter);
    if (!fromClient && (int)fire->shooter == SdlNetOwnNet()) {
        int predicted;

        /* The echo of our own shot: only its missile is new to us. */
        if (fire->has_client_seq && SdlNetTakeEcho(fire->client_seq, &predicted) &&
            predicted >= 0 && fire->has_ship_id)
            SdlNetRecordSpawn((int)fire->ship_id, predicted);
        return;
    }
    if (shooter == NET_INVALID_SLOT || shooter >= NET_SHIP_SLOTS || !NetInUse(shooter) ||
        SdlNetFreeTemporarySlots() < 5)
        return;
    NetApplyLock(shooter, fire);
    if (fire->gun != NULL && fire->gun->size == NET_DOS_GUN_SIZE)
        SdlNetWriteGun(shooter, gun, fire->gun, (int)fire->guns);
    missile = SdlNetFireGun(shooter, gun, &result);
    if (fromClient) {
        NetGunStore record;
        int guns;

        SdlNetReadGun(shooter, gun, &record, &guns);
        if (fire->gun != NULL && fire->gun->size <= sizeof(record.bytes)) {
            record.size = fire->gun->size;
            memcpy(record.bytes, fire->gun->bytes, fire->gun->size);
            guns = (int)fire->guns;
        }
        SdlNetQueueFire(shooter, gun, missile, fire->has_client_seq, fire->client_seq,
                        &record, guns, acShipTargetTable[shooter]);
        return;
    }
    if (missile >= 0) {
        SdlNetTakePredictedMissile(missile);
        if (fire->has_ship_id)
            SdlNetRecordSpawn((int)fire->ship_id, missile);
    }
}

static void NetReplayDamage(const wcnet_Damage *damage, int fromClient)
{
    FixedVector direction;
    NetHealth health;
    int target;
    int source = -1;
    int hasResult;

    if (!damage->has_ship_id)
        return;
    target = SdlNetToLocal((int)damage->ship_id);
    if (target == NET_INVALID_SLOT || !NetInUse(target) || SdlNetIsPlayerSlot(target))
        return;
    if (fromClient && (target >= NET_SHIP_SLOTS || aeObjectClass[target] < OBJECT_CLASS_SHIP))
        return;
    if (damage->has_shooter) {
        int shooter = SdlNetToLocal((int)damage->shooter);

        if (shooter != NET_INVALID_SLOT) {
            int bolt = NetFindBoltOf(shooter);

            source = bolt != -1 ? bolt : shooter;
        }
    }
    direction.x = 0;
    direction.y = 0;
    direction.z = 256;
    if (damage->has_pos) {
        direction.x = damage->pos.x;
        direction.y = damage->pos.y;
        direction.z = damage->pos.z;
    }
    if (fromClient) {
        /* A wingman's hit on a ship the host owns: the host's hooks
         * broadcast what comes of it. */
        SdlNetSetApplyingReport(1);
        inflict_damage((short)source, (short)target, (short)damage->quantity, &direction);
        SdlNetSetApplyingReport(0);
        return;
    }
    hasResult = damage->has_result && target < NET_SHIP_SLOTS &&
                SdlNetParseHealth(&damage->result, &health);
    SdlNetLog(3, "replay damage to slot %d qty %u%s", target, damage->quantity,
              hasResult ? " with the host's result" : "");
    /* With the host's result, the hit plays for its effects and any
     * explosion waits for the host's Despawn. */
    bNetHoldExplosions = hasResult;
    SdlNetSetReplaying(1);
    inflict_damage((short)source, (short)target, (short)damage->quantity, &direction);
    SdlNetSetReplaying(0);
    bNetHoldExplosions = 0;
    if (hasResult)
        SdlNetWriteHealth(target, &health, 0);
}

static void NetReplayDespawn(const wcnet_Despawn *despawn)
{
    int slot;
    int source = -1;

    if (!despawn->has_ship_id)
        return;
    slot = SdlNetToLocal((int)despawn->ship_id);
    if (slot == NET_INVALID_SLOT || !NetInUse(slot) || SdlNetIsPlayerSlot(slot))
        return;
    if (despawn->has_shooter) {
        source = SdlNetToLocal((int)despawn->shooter);
        if (source == NET_INVALID_SLOT)
            source = -1;
    }
    SdlNetLog(3, "replay despawn of slot %d%s%s", slot,
              despawn->has_explode && despawn->explode ? ", exploding" : "",
              despawn->has_destroyed ? (despawn->destroyed ? ", destroyed" : ", survived") : "");
    SdlNetSetReplaying(1);
    if (despawn->has_explode && despawn->explode != 0) {
        if (!despawn->has_destroyed) {
            explode((short)source, (short)slot);
        } else if (despawn->destroyed) {
            bNetDecided = 1;
            explode((short)source, (short)slot);
            bNetDecided = 0;
        }
    } else {
        remove_object((short)slot);
        SdlNetRecordDespawn((int)despawn->ship_id);
    }
    SdlNetSetReplaying(0);
    SdlNetTakePredictedMissile(slot);
}

static void NetReplayAutopilot(const wcnet_AutoPilotEvent *autopilot)
{
    bNetCinematic = 1;
    if (autopilot->finish_camera)
        visit_the_cinema(0, 0, 0);
    else
        visit_the_cinema((int)autopilot->cam_ship_type, (int)autopilot->cam_mode,
                         (short)autopilot->duration);
    bNetCinematic = 0;
}

void SdlNetReplayEvent(const wcnet_Event *event, int fromClient)
{
    if (fromClient) {
        if (event->has_fire)
            NetReplayFire(&event->fire, 1);
        else if (event->has_damage)
            NetReplayDamage(&event->damage, 1);
        return;
    }
    if (event->has_spawn)
        NetReplaySpawn(&event->spawn);
    if (event->has_fire)
        NetReplayFire(&event->fire, 0);
    if (event->has_damage)
        NetReplayDamage(&event->damage, 0);
    if (event->has_despawn)
        NetReplayDespawn(&event->despawn);
    if (event->has_autopiloting)
        NetReplayAutopilot(&event->autopiloting);
}

/* Rocks off clears the fields; on again restores those of the nav point. */
void SdlNetApplyRocks(int mode)
{
    MissionNavPoint *nav;
    int i;

    if (mode == NET_ROCKS_OFF) {
        remove_all_hazards();
        nCurrentHazardFieldTotal = 0;
        return;
    }
    if (nCurrentHazardFieldTotal != 0 || nCurrentNavigationPoint < 0 ||
        nCurrentNavigationPoint >= MISSION_NAV_POINT_COUNT)
        return;
    nav = &aMissionNavPoints[nCurrentNavigationPoint];
    SdlNetSetReplaying(1);
    for (i = 0; i < 10; i++)
        if (nav->missionShips[i] != -1 && SdlNetIsField(nav->missionShips[i]))
            init_ship(nav->missionShips[i], nCurrentNavigationPoint);
    SdlNetSetReplaying(0);
}
