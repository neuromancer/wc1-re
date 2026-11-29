/* The game's state as dosbox3d's WC1 protocol carries it. Positions and
 * health have WC.EXE's widths already; a gun record and the objective table
 * are re-encoded between the Kilrathi Saga's layouts and WC.EXE's. */
#include "wc1.h"
#include "net/net_internal.h"

#include <stdlib.h>
#include <string.h>

/* WC.EXE's objective records are 0x19 bytes (SaveGameDiskObjective's
 * layout); the progress the protocol carries starts 7 bytes into them. */
#define DOS_OBJECTIVE_SIZE 0x19
#define DOS_TREE_OFFSET 7

static void NetReadVector(const FixedVector *v, wcnet_Vector *out)
{
    out->x = v->x;
    out->y = v->y;
    out->z = v->z;
}

static void NetWriteVector(const wcnet_Vector *v, FixedVector *out)
{
    out->x = v->x;
    out->y = v->y;
    out->z = v->z;
}

void SdlNetReadLocation(int slot, wcnet_Location *loc)
{
    memset(loc, 0, sizeof(*loc));
    loc->has_pos = true;
    loc->pos.x = aShipPositionsArray[slot].x;
    loc->pos.y = aShipPositionsArray[slot].y;
    loc->pos.z = aShipPositionsArray[slot].z;
    loc->has_vel = true;
    NetReadVector(&aShipVelocity[slot], &loc->vel);
    loc->has_right = true;
    NetReadVector(&aShipRightVector[slot], &loc->right);
    loc->has_up = true;
    NetReadVector(&aShipUpVector[slot], &loc->up);
    loc->has_fore = true;
    NetReadVector(&aShipFwdVec[slot], &loc->fore);
    loc->has_set_speed = true;
    loc->set_speed = (uint32_t)anShipSpeed[slot];
}

void SdlNetWriteLocation(const wcnet_Location *loc, int slot)
{
    if (slot < 0 || slot >= SPACE_OBJECT_COUNT)
        return;
    if (loc->has_pos) {
        aShipPositionsArray[slot].x = loc->pos.x;
        aShipPositionsArray[slot].y = loc->pos.y;
        aShipPositionsArray[slot].z = loc->pos.z;
    }
    if (loc->has_vel)
        NetWriteVector(&loc->vel, &aShipVelocity[slot]);
    if (loc->has_right && loc->has_up && loc->has_fore) {
        NetWriteVector(&loc->right, &aShipRightVector[slot]);
        NetWriteVector(&loc->up, &aShipUpVector[slot]);
        NetWriteVector(&loc->fore, &aShipFwdVec[slot]);
    }
    if (loc->has_set_speed)
        anShipSpeed[slot] = (int)loc->set_speed;
}

void SdlNetReadHealth(int slot, NetHealth *health)
{
    memset(health, 0, sizeof(*health));
    health->shield[0] = aasShipShield[slot][0];
    health->shield[1] = aasShipShield[slot][1];
    health->shieldMax[0] = aasShipMaximumShieldTable[slot][0];
    health->shieldMax[1] = aasShipMaximumShieldTable[slot][1];
    memcpy(health->armor, aasShipArmor[slot], sizeof(health->armor));
    health->damagePoints = asShipAccumulatedDmg[slot];
    health->coreHp = (unsigned char)acPilotHitPointsArray[slot];
    health->hullCounter = (unsigned char)acShipDmg[slot];
    health->pilot = (unsigned char)acShipRating[slot];
    health->gunDamage = (unsigned char)acShipDestroyedWeaponCountArray[slot];
    health->engineFlag = (unsigned char)acShipCommunicatorArray[slot];
    health->gunEnergy = asShipWpnEnergyList[slot];
}

void SdlNetWriteHealth(int slot, const NetHealth *health, int keepPilot)
{
    if (slot < 0 || slot >= NET_SHIP_SLOTS)
        return;
    aasShipShield[slot][0] = health->shield[0];
    aasShipShield[slot][1] = health->shield[1];
    aasShipMaximumShieldTable[slot][0] = health->shieldMax[0];
    aasShipMaximumShieldTable[slot][1] = health->shieldMax[1];
    memcpy(aasShipArmor[slot], health->armor, sizeof(health->armor));
    asShipAccumulatedDmg[slot] = health->damagePoints;
    acPilotHitPointsArray[slot] = (signed char)health->coreHp;
    acShipDmg[slot] = (signed char)health->hullCounter;
    if (!keepPilot)
        acShipRating[slot] = (signed char)health->pilot;
    acShipDestroyedWeaponCountArray[slot] = (signed char)health->gunDamage;
    acShipCommunicatorArray[slot] = (signed char)health->engineFlag;
    asShipWpnEnergyList[slot] = health->gunEnergy;
}

/* dosbox3d takes a snapshot only with all eight of its array entries. */
int SdlNetParseHealth(const wcnet_ShipHealth *wire, NetHealth *health)
{
    int i;

    if (wire->shield_count != 2 || wire->shield_max_count != 2 ||
        wire->armor_count != 4)
        return 0;
    memset(health, 0, sizeof(*health));
    for (i = 0; i < 2; i++) {
        health->shield[i] = (short)wire->shield[i];
        health->shieldMax[i] = (short)wire->shield_max[i];
    }
    for (i = 0; i < 4; i++)
        health->armor[i] = (short)wire->armor[i];
    health->damagePoints = (short)wire->damage_points;
    health->coreHp = (unsigned char)wire->core_hp;
    health->hullCounter = (unsigned char)wire->hull_counter;
    health->pilot = (unsigned char)wire->state_byte;
    health->gunDamage = (unsigned char)wire->gun_damage;
    health->engineFlag = (unsigned char)wire->engine_flag;
    health->gunEnergy = (short)wire->gun_energy;
    return 1;
}

void SdlNetBindHealth(wcnet_ShipHealth *wire, NetHealthStore *store)
{
    wire->shield = &store->values[0];
    wire->shield_count = 2;
    wire->shield_max = &store->values[2];
    wire->shield_max_count = 2;
    wire->armor = &store->values[4];
    wire->armor_count = 4;
}

void SdlNetFillHealth(wcnet_ShipHealth *wire, NetHealthStore *store, const NetHealth *health)
{
    int i;

    memset(wire, 0, sizeof(*wire));
    for (i = 0; i < 2; i++) {
        store->values[i] = health->shield[i];
        store->values[2 + i] = health->shieldMax[i];
    }
    for (i = 0; i < 4; i++)
        store->values[4 + i] = health->armor[i];
    SdlNetBindHealth(wire, store);
    wire->has_damage_points = true;
    wire->damage_points = health->damagePoints;
    wire->has_core_hp = true;
    wire->core_hp = health->coreHp;
    wire->has_hull_counter = true;
    wire->hull_counter = health->hullCounter;
    wire->has_state_byte = true;
    wire->state_byte = health->pilot;
    wire->has_gun_damage = true;
    wire->gun_damage = health->gunDamage;
    wire->has_engine_flag = true;
    wire->engine_flag = health->engineFlag;
    wire->has_gun_energy = true;
    wire->gun_energy = health->gunEnergy;
}

static ShipWeaponSlot *NetGunSlot(int slot, int gun)
{
    return (ShipWeaponSlot *)((unsigned char *)aShipWeaponsTable[slot] + 1 +
                              gun * sizeof(ShipWeaponSlot));
}

/* A gun as WC.EXE keeps it: type word, hardpoint word, disabled byte. */
void SdlNetReadGun(int slot, int gun, NetGunStore *store, int *guns)
{
    ShipWeaponSlot weapon;
    unsigned short type;
    unsigned short hardpoint;

    memcpy(&weapon, NetGunSlot(slot, gun), sizeof(weapon));
    type = (unsigned short)weapon.type;
    hardpoint = (unsigned short)weapon.hardpoint;
    store->size = NET_DOS_GUN_SIZE;
    store->bytes[0] = (pb_byte_t)type;
    store->bytes[1] = (pb_byte_t)(type >> 8);
    store->bytes[2] = (pb_byte_t)hardpoint;
    store->bytes[3] = (pb_byte_t)(hardpoint >> 8);
    store->bytes[4] = (pb_byte_t)weapon.disabled;
    *guns = (unsigned char)aShipWeaponsTable[slot][0];
}

void SdlNetWriteGun(int slot, int gun, const pb_bytes_array_t *record, int guns)
{
    ShipWeaponSlot weapon;

    if (record == NULL || record->size != NET_DOS_GUN_SIZE || gun < 0 || gun >= 10 ||
        slot < 0 || slot >= NET_SHIP_SLOTS)
        return;
    weapon.type = (enum ObjectType)(short)(record->bytes[0] | (record->bytes[1] << 8));
    weapon.hardpoint = (short)(record->bytes[2] | (record->bytes[3] << 8));
    weapon.disabled = (signed char)record->bytes[4];
    memcpy(NetGunSlot(slot, gun), &weapon, sizeof(weapon));
    aShipWeaponsTable[slot][0] = (signed char)guns;
}

static void NetPut16(unsigned char *at, int value)
{
    at[0] = (unsigned char)value;
    at[1] = (unsigned char)(value >> 8);
}

static short NetGet16(const unsigned char *at)
{
    return (short)(at[0] | (at[1] << 8));
}

static void NetPut32(unsigned char *at, int value)
{
    NetPut16(at, value);
    NetPut16(at + 2, value >> 16);
}

static int NetGet32(const unsigned char *at)
{
    return (int)((unsigned)(unsigned short)NetGet16(at) |
                 ((unsigned)(unsigned short)NetGet16(at + 2) << 16));
}

/* WC.EXE's objective table, from the Kilrathi Saga's. The two pointers of a
 * record (+9 and +0xB) have no meaning across machines and stay zero. */
void SdlNetReadTree(unsigned char tree[NET_TREE_SIZE])
{
    unsigned char dos[MISSION_OBJECTIVE_COUNT * DOS_OBJECTIVE_SIZE];
    int i;

    memset(dos, 0, sizeof(dos));
    for (i = 0; i < MISSION_OBJECTIVE_COUNT; i++) {
        const MissionObjective *objective = &aMissionObjectivesArray[i];
        unsigned char *at = dos + i * DOS_OBJECTIVE_SIZE;

        NetPut16(at + 0x00, objective->mapX);
        NetPut16(at + 0x02, objective->mapY);
        at[0x04] = objective->field_4;
        NetPut16(at + 0x05, objective->type);
        at[0x07] = (unsigned char)objective->index;
        at[0x08] = objective->flags;
        NetPut32(at + 0x0D, objective->position.x);
        NetPut32(at + 0x11, objective->position.y);
        NetPut32(at + 0x15, objective->position.z);
    }
    memcpy(tree, dos + DOS_TREE_OFFSET, NET_TREE_SIZE);
}

/* The host's progress into our table, field by field where the blob covers
 * a whole field; our own pointers stay. */
void SdlNetWriteTree(const pb_bytes_array_t *tree)
{
    unsigned char dos[MISSION_OBJECTIVE_COUNT * DOS_OBJECTIVE_SIZE];
    int i;

    if (tree == NULL || tree->size != NET_TREE_SIZE)
        return;
    memset(dos, 0, sizeof(dos));
    memcpy(dos + DOS_TREE_OFFSET, tree->bytes, NET_TREE_SIZE);
    for (i = 0; i < MISSION_OBJECTIVE_COUNT; i++) {
        MissionObjective *objective = &aMissionObjectivesArray[i];
        const unsigned char *at = dos + i * DOS_OBJECTIVE_SIZE;
        int start = i * DOS_OBJECTIVE_SIZE;
        int end = DOS_TREE_OFFSET + NET_TREE_SIZE;

#define NET_COVERS(offset, size) \
    (start + (offset) >= DOS_TREE_OFFSET && start + (offset) + (size) <= end)
        if (NET_COVERS(0x00, 2))
            objective->mapX = NetGet16(at + 0x00);
        if (NET_COVERS(0x02, 2))
            objective->mapY = NetGet16(at + 0x02);
        if (NET_COVERS(0x04, 1))
            objective->field_4 = at[0x04];
        if (NET_COVERS(0x05, 2))
            objective->type = NetGet16(at + 0x05);
        if (NET_COVERS(0x07, 1))
            objective->index = (signed char)at[0x07];
        if (NET_COVERS(0x08, 1))
            objective->flags = at[0x08];
        if (NET_COVERS(0x0D, 12)) {
            objective->position.x = NetGet32(at + 0x0D);
            objective->position.y = NetGet32(at + 0x11);
            objective->position.z = NetGet32(at + 0x15);
        }
#undef NET_COVERS
    }
}

/* As dosbox3d counts them: up to the record whose type is -1, at most 15. */
int SdlNetObjectiveCount(void)
{
    int count = 0;

    while (count < 15 && aMissionObjectivesArray[count].type != -1 &&
           (short)aMissionObjectivesArray[count].type != -1)
        count++;
    return count;
}

void SdlNetReadObjectiveFlags(unsigned char *flags, int *count)
{
    int i;

    *count = SdlNetObjectiveCount();
    for (i = 0; i < *count; i++)
        flags[i] = aMissionObjectivesArray[i].flags;
}

void SdlNetWriteObjectiveFlags(const pb_bytes_array_t *flags, int merge)
{
    int count = SdlNetObjectiveCount();
    int i;

    if (flags == NULL || (int)flags->size != count)
        return;
    for (i = 0; i < count; i++) {
        if (merge)
            aMissionObjectivesArray[i].flags |= flags->bytes[i];
        else
            aMissionObjectivesArray[i].flags = flags->bytes[i];
    }
}

/* A bytes field for an outgoing message; free it with free(). */
pb_bytes_array_t *SdlNetBytes(const void *data, size_t size)
{
    pb_bytes_array_t *bytes = (pb_bytes_array_t *)malloc(PB_BYTES_ARRAY_T_ALLOCSIZE(size));

    if (bytes != NULL) {
        bytes->size = (pb_size_t)size;
        if (size != 0)
            memcpy(bytes->bytes, data, size);
    }
    return bytes;
}
