/* Gyro aiming: a game controller's gyroscope turns the player's ship as far
 * as the controller turns, on top of the sticks and up to the ship's top
 * turn rates, in WC1 and in SWC. The controllers stream their gyroscopes
 * only in flight (joystick.c). */
#include "wc1.h"

#include "gyro.h"

/* Readings that stay this close, in degrees a second, for SDL_GYRO_STILL_TIME
   seconds come from a controller at rest; their average is the gyroscope's
   offset. */
#define SDL_GYRO_STILL_RANGE 1.5f
#define SDL_GYRO_STILL_TIME 1.0f
/* Slower turns, in degrees a second, fade out: the hand's tremor and what
   is left of the offset. */
#define SDL_GYRO_SMALL_SPEED 2.0f
/* A longer gap between readings, in microseconds, is not a turn. */
#define SDL_GYRO_GAP 50000
/* SDL reports radians a second. */
#define SDL_GYRO_DEGREES_PER_RADIAN 57.2957795f
/* Steps further apart, in milliseconds, are a new flight or a pause: what
   the controller turned in between is dropped. */
#define SDL_GYRO_STALE 500

typedef struct SdlGyro {
    SDL_JoystickID instanceId;
    Uint64 timestamp;
    float offset[2];
    /* The readings since the controller last moved. */
    float stillTime;
    float minimum[2];
    float maximum[2];
    float sum[2];
    int samples;
} SdlGyro;

static int g_bSdlGyroAiming;
static SdlGyro g_aSdlGyros[2];
static int g_nSdlLastGyro;
/* Degrees the controller turned up and to the left since the last step. */
static float g_afSdlGyroTurn[2];
static Uint32 g_dwSdlGyroStep;

void SdlSetGyroAiming(int enabled)
{
    g_bSdlGyroAiming = enabled != 0;
}

/* The two controllers that turned last, each with its own offset. */
static SdlGyro *SdlFindGyro(SDL_JoystickID instanceId)
{
    SdlGyro *gyro;

    if (g_aSdlGyros[g_nSdlLastGyro].instanceId != instanceId) {
        g_nSdlLastGyro ^= 1;
        gyro = &g_aSdlGyros[g_nSdlLastGyro];
        if (gyro->instanceId != instanceId) {
            SDL_zerop(gyro);
            gyro->instanceId = instanceId;
        }
    }
    return &g_aSdlGyros[g_nSdlLastGyro];
}

static void SdlTrackGyroOffset(SdlGyro *gyro, const float rate[2], float elapsed)
{
    int axis;

    for (axis = 0; axis < 2; axis++) {
        if (gyro->samples > 0 &&
            (rate[axis] - gyro->minimum[axis] > SDL_GYRO_STILL_RANGE ||
             gyro->maximum[axis] - rate[axis] > SDL_GYRO_STILL_RANGE))
            gyro->samples = 0;
    }
    if (gyro->samples == 0) {
        gyro->stillTime = 0.0f;
        for (axis = 0; axis < 2; axis++) {
            gyro->minimum[axis] = rate[axis];
            gyro->maximum[axis] = rate[axis];
            gyro->sum[axis] = 0.0f;
        }
    }
    for (axis = 0; axis < 2; axis++) {
        gyro->minimum[axis] = SDL_min(gyro->minimum[axis], rate[axis]);
        gyro->maximum[axis] = SDL_max(gyro->maximum[axis], rate[axis]);
        gyro->sum[axis] += rate[axis];
    }
    gyro->samples++;
    gyro->stillTime += elapsed;
    if (gyro->stillTime >= SDL_GYRO_STILL_TIME) {
        for (axis = 0; axis < 2; axis++)
            gyro->offset[axis] = gyro->sum[axis] / gyro->samples;
        gyro->samples = 0;
    }
}

void SdlHandleGyroEvent(const SDL_ControllerSensorEvent *event)
{
#if SDL_VERSION_ATLEAST(2, 26, 0)
    SdlGyro *gyro;
    Uint64 gap;
    float rate[2];
    float elapsed;
    float speed;
    int axis;

    if (!g_bSdlGyroAiming || event->sensor != SDL_SENSOR_GYRO)
        return;
    gyro = SdlFindGyro(event->which);
    gap = event->timestamp_us - gyro->timestamp;
    gyro->timestamp = event->timestamp_us;
    if (gap == 0 || gap > SDL_GYRO_GAP)
        return;
    elapsed = (float)gap / 1000000.0f;
    /* Up and to the left are positive. */
    for (axis = 0; axis < 2; axis++)
        rate[axis] = event->data[axis] * SDL_GYRO_DEGREES_PER_RADIAN;
    SdlTrackGyroOffset(gyro, rate, elapsed);
    for (axis = 0; axis < 2; axis++)
        rate[axis] -= gyro->offset[axis];
    speed = SDL_sqrtf(rate[0] * rate[0] + rate[1] * rate[1]);
    if (speed < SDL_GYRO_SMALL_SPEED)
        elapsed *= speed / SDL_GYRO_SMALL_SPEED;
    for (axis = 0; axis < 2; axis++)
        g_afSdlGyroTurn[axis] += rate[axis] * elapsed;
#else
    /* Older SDL gives no sensor timestamps. */
    (void)event;
#endif
}

/* Up to the stick's full push, 9 steps of rate / 8 degrees. */
static short SdlAddGyroTurn(short rotation, int turn, short rate)
{
    int top = rate * 9 / 8;

    return (short)SDL_clamp(rotation + turn, -top, top);
}

void SdlApplyGyroAiming(void)
{
    const ObjectTypeData *ship;
    Uint32 now;
    int pitch;
    int yaw;

    if (!g_bSdlGyroAiming)
        return;
    SdlEnableJoystickGyros(1);
    now = SDL_GetTicks();
    if (now - g_dwSdlGyroStep > SDL_GYRO_STALE) {
        g_afSdlGyroTurn[0] = 0.0f;
        g_afSdlGyroTurn[1] = 0.0f;
    }
    g_dwSdlGyroStep = now;
    /* Whole degrees; the rest waits for the next step. */
    pitch = (int)g_afSdlGyroTurn[0];
    yaw = (int)g_afSdlGyroTurn[1];
    g_afSdlGyroTurn[0] -= (float)pitch;
    g_afSdlGyroTurn[1] -= (float)yaw;
    /* As players_flight_dynamics turns: pitch from yawRate, nose down
       positive; yaw from pitchRate, left positive. */
    ship = &aObjectTypeData[stCampaignState.playerShipType];
    anObjPitchRot[0] = SdlAddGyroTurn(anObjPitchRot[0], -pitch, ship->yawRate);
    anObjectYawRotation[0] = SdlAddGyroTurn(anObjectYawRotation[0], yaw, ship->pitchRate);
}
