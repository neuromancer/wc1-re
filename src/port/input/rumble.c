/* Rumble on the joystick that flies: the afterburner while it burns, and
 * brief pulses for weapons, damage and collisions. */
#include "wc1.h"

#include "joystick_internal.h"
#include "rumble.h"

static int g_bSdlJoystickRumbleEnabled;
static int g_nSdlRumblingJoystick = -1;
static Uint16 g_wSdlRumbleLow;
static Uint16 g_wSdlRumbleHigh;
static Uint32 g_dwSdlRumbleDeadline;
/* Each slot's rumble: -1 unavailable, 0 untested, 1 available. */
static int g_anSdlRumbleSupport[2];

void SdlEnableJoystickRumble(void)
{
    g_bSdlJoystickRumbleEnabled = 1;
}

static void SdlStopJoystickRumble(void)
{
    SdlJoystickDevice *device;

    if (g_nSdlRumblingJoystick < 0 ||
        g_nSdlRumblingJoystick >= 2)
        return;
    device = SdlJoystickInSlot(g_nSdlRumblingJoystick);
    if (device->joystick != 0 && g_anSdlRumbleSupport[g_nSdlRumblingJoystick] > 0)
        SDL_JoystickRumble(device->joystick, 0, 0, 0);
    g_nSdlRumblingJoystick = -1;
}

static void SdlSendJoystickRumble(int slot, Uint16 low, Uint16 high)
{
    SdlJoystickDevice *device;

    device = SdlJoystickInSlot(slot);
    if (device->joystick == 0 || g_anSdlRumbleSupport[slot] < 0)
        return;
    /* Brief renewals expire safely if a pause or modal dialog stops updates. */
    if (SDL_JoystickRumble(device->joystick, low, high, 100) != 0) {
        g_anSdlRumbleSupport[slot] = -1;
        if (SdlJoystickDebugging()) {
            printf("SDL joystick slot %d does not support rumble: %s\n",
                   slot, SDL_GetError());
            fflush(stdout);
        }
        SDL_ClearError();
        return;
    }
    if (g_anSdlRumbleSupport[slot] == 0 && SdlJoystickDebugging()) {
        printf("SDL joystick slot %d rumble enabled\n", slot);
        fflush(stdout);
    }
    g_anSdlRumbleSupport[slot] = 1;
    g_nSdlRumblingJoystick = slot;
}

void SdlUpdateJoystickRumble(void)
{
    Uint16 low;
    Uint16 high;
    Uint32 now;
    int activeSlot;

    if (!g_bSdlJoystickRumbleEnabled)
        return;
    activeSlot = nCurrentActiveInputDevice;
    if (!SdlJoystickInFlight() || activeSlot < 0 ||
        activeSlot >= 2 ||
        SdlJoystickInSlot(activeSlot)->joystick == 0) {
        SdlStopJoystickRumble();
        return;
    }
    if (g_nSdlRumblingJoystick != -1 &&
        g_nSdlRumblingJoystick != activeSlot)
        SdlStopJoystickRumble();

    low = 0;
    high = 0;
    if (anShipFuelsTable[0] > 0 &&
        aeSpecialManeuvers[0] ==
            SPECIAL_MANEUVER_AFTERBURNER &&
        asShipAfterburnerTimer[0] > 0) {
        low = 0x6000;
        high = 0x3000;
    }

    now = SDL_GetTicks();
    if (g_dwSdlRumbleDeadline != 0 &&
        !SDL_TICKS_PASSED(now, g_dwSdlRumbleDeadline)) {
        if (low < g_wSdlRumbleLow)
            low = g_wSdlRumbleLow;
        if (high < g_wSdlRumbleHigh)
            high = g_wSdlRumbleHigh;
    } else {
        g_wSdlRumbleLow = 0;
        g_wSdlRumbleHigh = 0;
        g_dwSdlRumbleDeadline = 0;
    }

    if (low == 0 && high == 0) {
        SdlStopJoystickRumble();
        return;
    }
    SdlSendJoystickRumble(activeSlot, low, high);
}

static void SdlQueueJoystickRumble(Uint16 low, Uint16 high,
                                      Uint32 duration)
{
    Uint32 deadline;
    Uint32 now;

    if (!g_bSdlJoystickRumbleEnabled)
        return;

    now = SDL_GetTicks();
    deadline = now + duration;
    if (deadline == 0)
        deadline = 1;
    if (g_dwSdlRumbleDeadline == 0 ||
        SDL_TICKS_PASSED(now, g_dwSdlRumbleDeadline)) {
        g_wSdlRumbleLow = low;
        g_wSdlRumbleHigh = high;
        g_dwSdlRumbleDeadline = deadline;
    } else {
        if (g_wSdlRumbleLow < low)
            g_wSdlRumbleLow = low;
        if (g_wSdlRumbleHigh < high)
            g_wSdlRumbleHigh = high;
        if (SDL_TICKS_PASSED(deadline, g_dwSdlRumbleDeadline))
            g_dwSdlRumbleDeadline = deadline;
    }
    SdlUpdateJoystickRumble();
}

void SdlQueueJoystickWeaponRumble(int weaponType)
{
    Uint16 low;
    Uint16 high;
    Uint32 duration;

    /* Lasers fire continuously, so feedback here quickly becomes noise. */
    switch ((enum ObjectType)weaponType) {
    case OBJECT_TYPE_LASER_CANNON:
        return;
    case OBJECT_TYPE_NEUTRON_PARTICLE_GUN:
        low = 0x6000;
        high = 0x7800;
        duration = 75;
        break;
    case OBJECT_TYPE_MASS_DRIVER_CANNON:
    case OBJECT_TYPE_TURRET:
        low = 0x7800;
        high = 0x6000;
        duration = 90;
        break;
    case OBJECT_TYPE_DUMB_FIRE_MISSILE:
        low = 0x9000;
        high = 0x6000;
        duration = 150;
        break;
    case OBJECT_TYPE_HEAT_SEEKING_MISSILE:
        low = 0x8800;
        high = 0x5800;
        duration = 170;
        break;
    case OBJECT_TYPE_FF_MISSILE:
        low = 0x8000;
        high = 0x6800;
        duration = 180;
        break;
    case OBJECT_TYPE_IMAGE_RECOGNITION_MISSILE:
        low = 0x9000;
        high = 0x5800;
        duration = 170;
        break;
    case OBJECT_TYPE_TORPEDO:
        low = 0xa000;
        high = 0x6800;
        duration = 200;
        break;
    default:
        return;
    }
    SdlQueueJoystickRumble(low, high, duration);
}

void SdlQueueJoystickDamageRumble(int damage)
{
    if (damage <= 0)
        return;
    if (damage < 16) {
        SdlQueueJoystickRumble(0x5800, 0x7000, 90);
    } else if (damage < 64) {
        SdlQueueJoystickRumble(0x7800, 0x8000, 130);
    } else {
        SdlQueueJoystickRumble(0xa000, 0x9000, 180);
    }
}

void SdlQueueJoystickCollisionRumble(int collisionSpeed)
{
    if (collisionSpeed <= 0)
        return;
    if (collisionSpeed < 10) {
        SdlQueueJoystickRumble(0x6800, 0x5000, 110);
    } else if (collisionSpeed < 30) {
        SdlQueueJoystickRumble(0x8800, 0x6800, 160);
    } else {
        SdlQueueJoystickRumble(0xb000, 0x7800, 220);
    }
}


void SdlOpenJoystickRumble(int slot, SDL_Joystick *joystick)
{
    g_anSdlRumbleSupport[slot] = 0;
#if SDL_VERSION_ATLEAST(2, 0, 18)
    if (g_bSdlJoystickRumbleEnabled) {
        if (SDL_JoystickHasRumble(joystick) == SDL_FALSE)
            g_anSdlRumbleSupport[slot] = -1;
        printf("SDL joystick slot %d %s rumble support\n", slot,
               g_anSdlRumbleSupport[slot] < 0 ? "does not expose" : "exposes");
        fflush(stdout);
    }
#else
    (void)joystick;
#endif
}

void SdlCloseJoystickRumble(int slot)
{
    SdlJoystickDevice *device = SdlJoystickInSlot(slot);

    if (device->joystick != 0 && g_anSdlRumbleSupport[slot] > 0)
        SDL_JoystickRumble(device->joystick, 0, 0, 0);
    if (g_nSdlRumblingJoystick == slot)
        g_nSdlRumblingJoystick = -1;
    g_anSdlRumbleSupport[slot] = 0;
}

void SdlEndJoystickRumble(void)
{
    g_wSdlRumbleLow = 0;
    g_wSdlRumbleHigh = 0;
    g_dwSdlRumbleDeadline = 0;
    SdlStopJoystickRumble();
}
