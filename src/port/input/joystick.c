/* Joysticks and gamepads: the devices in the game's two joystick slots, the
 * joystick modes, and their buttons, hats and axes in flight and elsewhere.
 * The Custom mode's bindings are in pad_controls.c, rumble in rumble.c. */
#include "wc1.h"
#include "joystick_calibration.h"
#include "joystick_internal.h"
#include "pad_bindings.h"

typedef enum SdlJoystickButton {
    SDL_PORT_JOYSTICK_BUTTON_A,
    SDL_PORT_JOYSTICK_BUTTON_B,
    SDL_PORT_JOYSTICK_BUTTON_X,
    SDL_PORT_JOYSTICK_BUTTON_Y,
    SDL_PORT_JOYSTICK_BUTTON_LEFT_SHOULDER,
    SDL_PORT_JOYSTICK_BUTTON_RIGHT_SHOULDER,
    SDL_PORT_JOYSTICK_BUTTON_LEFT_TRIGGER,
    SDL_PORT_JOYSTICK_BUTTON_RIGHT_TRIGGER,
    SDL_PORT_JOYSTICK_BUTTON_BACK = 8,
    SDL_PORT_JOYSTICK_BUTTON_START,
    SDL_PORT_JOYSTICK_BUTTON_LEFT_STICK,
    SDL_PORT_JOYSTICK_BUTTON_RIGHT_STICK,
    SDL_PORT_JOYSTICK_BUTTON_DPAD_UP,
    SDL_PORT_JOYSTICK_BUTTON_DPAD_DOWN,
    SDL_PORT_JOYSTICK_BUTTON_DPAD_LEFT,
    SDL_PORT_JOYSTICK_BUTTON_DPAD_RIGHT
} SdlJoystickButton;

static SdlJoystickDevice g_aSdlJoystickDevices[2];
static int g_bSdlJoystickDebug;
static int g_bSdlJoystickInputStarted;
static int g_bSdlJoystickSpaceflightActive;
/* Gyro aiming's sensors stream only in flight. */
static int g_bSdlJoystickGyros;
static int joystickRetryMode;
static int g_bSdlTwoAxisModifierActive;
static int g_nSdlCommunicationMenuSelection;
static SdlJoystickMode g_eSdlJoystickMode;
/* A preset mode's source, the Steam Deck or the Steam Controller; Automatic
 * in the other modes. */
static int g_nSdlPadPreset;
static int g_nSdlJoystickSource;
static SdlJoystickAxesMode g_eSdlJoystickAxesMode;
static int g_nSdlJoystickDeadZone = SDL_JOYSTICK_DEAD_ZONE_ORIGINAL;
static int g_bSdlJoystickMouseTurning;

static void SdlCloseJoystick(SdlJoystickDevice *device);

SdlJoystickDevice *SdlJoystickInSlot(int slot)
{
    return &g_aSdlJoystickDevices[slot];
}

SdlJoystickMode SdlJoystickModeSetting(void)
{
    return g_eSdlJoystickMode;
}

SdlJoystickAxesMode SdlJoystickAxesSetting(void)
{
    return g_eSdlJoystickAxesMode;
}

int SdlPadPreset(void)
{
    return g_nSdlPadPreset;
}

int SdlPadChosenSource(void)
{
    return g_nSdlJoystickSource;
}

int SdlJoystickDebugging(void)
{
    return g_bSdlJoystickDebug;
}

int SdlJoystickInFlight(void)
{
    return g_bSdlJoystickSpaceflightActive;
}

int SdlSetJoystickDeadZone(int percent)
{
    if (percent < 0 || percent > SDL_JOYSTICK_DEAD_ZONE_MAXIMUM)
        return 0;
    g_nSdlJoystickDeadZone = percent;
    return 1;
}

void SdlSetJoystickMouseTurning(int enabled)
{
    g_bSdlJoystickMouseTurning = enabled != 0;
}

/* LoadJoystickCalibrationFile's dead zone arguments. */
short SdlGetJoystickDeadZoneSteps(void)
{
    return (short)SdlJoystickDeadZoneSteps(g_nSdlJoystickDeadZone);
}

static void SdlRefreshJoysticks(void);

/* A missing joystick samples as 0xffff, a position, not as -1. */
int SdlAcceptJoystickCalibration(short device,
                                 unsigned short minimumX, unsigned short minimumY,
                                 unsigned short maximumX, unsigned short maximumY,
                                 unsigned short centreX, unsigned short centreY)
{
    if (device < 0 || device >= 2)
        return 0;
    SdlRefreshJoysticks();
    return g_aSdlJoystickDevices[device].joystick != 0 &&
        SdlJoystickAxisCalibrationValid(minimumX, centreX, maximumX) &&
        SdlJoystickAxisCalibrationValid(minimumY, centreY, maximumY);
}

void SdlRestoreJoystickCalibration(unsigned short minimumX, unsigned short minimumY,
                                   unsigned short maximumX, unsigned short maximumY,
                                   short horizontalRange, short verticalRange)
{
    SdlJoystickAxis axis;

    SdlCalibrateJoystickAxis(&axis, minimumX, nJoystickCentreX, maximumX,
                             horizontalRange);
    nCurrentJoystickLeftScale = axis.lowScale;
    nJoystickRightScale = axis.highScale;
    nStickMinimumPositionX = axis.minimum;
    nStickMaxX = axis.maximum;
    SdlCalibrateJoystickAxis(&axis, minimumY, nJoystickCentreY, maximumY,
                             verticalRange);
    nJoystickUpScale = axis.lowScale;
    nJoystickDownScaleValue = axis.highScale;
    nStickMinimumPositionY = axis.minimum;
    nStickMaxY = axis.maximum;
}

void SdlShapeJoystickDeadZone(InputDeviceSample *sample)
{
    SdlJoystickAxis axis;

    axis.centre = nJoystickCentreX;
    axis.lowScale = nCurrentJoystickLeftScale;
    axis.highScale = nJoystickRightScale;
    axis.minimum = nStickMinimumPositionX;
    axis.maximum = nStickMaxX;
    sample->x = SdlShapeJoystickPosition(&axis, sample->x, g_nSdlJoystickDeadZone);
    axis.centre = nJoystickCentreY;
    axis.lowScale = nJoystickUpScale;
    axis.highScale = nJoystickDownScaleValue;
    axis.minimum = nStickMinimumPositionY;
    axis.maximum = nStickMaxY;
    sample->y = SdlShapeJoystickPosition(&axis, sample->y, g_nSdlJoystickDeadZone);
}

int SdlPadSource(void)
{
    return g_nSdlPadPreset != SDL_PAD_SOURCE_AUTO ? g_nSdlPadPreset : g_nSdlJoystickSource;
}

/* Whether the Custom mode binds a joystick's numbered inputs. */
static int SdlPadRawSource(void)
{
    return g_eSdlJoystickMode == SDL_PORT_JOYSTICK_CUSTOM &&
        SdlPadSource() == SDL_PAD_SOURCE_JOYSTICK;
}

/* SDL reads a Steam Controller itself only when asked, as Steam usually
 * does; its source asks. */
static void SdlUseSteamControllerDriver(void)
{
    if (g_eSdlJoystickMode == SDL_PORT_JOYSTICK_CUSTOM &&
        SdlPadSource() == SDL_PAD_SOURCE_STEAM_CONTROLLER)
        SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_STEAM, "1");
}

int SdlSetJoystickMode(const char *name)
{
    int wasRaw = SdlPadRawSource();
    int slot;

    if (strcmp(name, "original") == 0)
        g_eSdlJoystickMode = SDL_PORT_JOYSTICK_ORIGINAL;
    else if (strcmp(name, "4button-2axis") == 0)
        g_eSdlJoystickMode = SDL_PORT_JOYSTICK_FOUR_BUTTON_TWO_AXIS;
    else if (strcmp(name, "4button-4axis") == 0)
        g_eSdlJoystickMode = SDL_PORT_JOYSTICK_FOUR_BUTTON_FOUR_AXIS;
    else if (strcmp(name, "custom") == 0 || strcmp(name, "steam-deck") == 0 ||
             strcmp(name, "steam-controller") == 0)
        g_eSdlJoystickMode = SDL_PORT_JOYSTICK_CUSTOM;
    else
        return 0;
    g_nSdlPadPreset = strcmp(name, "steam-deck") == 0 ? SDL_PAD_SOURCE_STEAM_DECK
        : strcmp(name, "steam-controller") == 0 ? SDL_PAD_SOURCE_STEAM_CONTROLLER
        : SDL_PAD_SOURCE_AUTO;
    SdlUseSteamControllerDriver();
    if (wasRaw != SdlPadRawSource()) {
        for (slot = 0; slot < 2; slot++)
            SdlCloseJoystick(&g_aSdlJoystickDevices[slot]);
        if (g_bSdlJoystickInputStarted)
            SdlRefreshJoysticks();
    }
    return 1;
}

int SdlSetJoystickSource(int source)
{
    int wasRaw = SdlPadRawSource();
    int slot;

    if (source < SDL_PAD_SOURCE_AUTO || source > SDL_PAD_SOURCE_STEAM_CONTROLLER)
        return 0;
    g_nSdlJoystickSource = source;
    SdlUseSteamControllerDriver();
    if (wasRaw != SdlPadRawSource()) {
        for (slot = 0; slot < 2; slot++)
            SdlCloseJoystick(&g_aSdlJoystickDevices[slot]);
        if (g_bSdlJoystickInputStarted)
            SdlRefreshJoysticks();
    }
    return 1;
}

int SdlSetJoystickAxesMode(const char *name)
{
    if (strcmp(name, "twin-stick-roll") == 0)
        g_eSdlJoystickAxesMode =
            SDL_PORT_JOYSTICK_AXES_TWIN_STICK_ROLL;
    else if (strcmp(name, "twin-stick-yaw") == 0)
        g_eSdlJoystickAxesMode =
            SDL_PORT_JOYSTICK_AXES_TWIN_STICK_YAW;
    else if (strcmp(name, "hotas-yaw") == 0)
        g_eSdlJoystickAxesMode = SDL_PORT_JOYSTICK_AXES_HOTAS_YAW;
    else if (strcmp(name, "hotas-roll") == 0)
        g_eSdlJoystickAxesMode = SDL_PORT_JOYSTICK_AXES_HOTAS_ROLL;
    else if (strcmp(name, "linear-throttle") == 0)
        g_eSdlJoystickAxesMode =
            SDL_PORT_JOYSTICK_AXES_LINEAR_THROTTLE;
    else if (strcmp(name, "rudder-yaw") == 0)
        g_eSdlJoystickAxesMode = SDL_PORT_JOYSTICK_AXES_RUDDER_YAW;
    else if (strcmp(name, "rudder-roll") == 0)
        g_eSdlJoystickAxesMode = SDL_PORT_JOYSTICK_AXES_RUDDER_ROLL;
    else
        return 0;
    return 1;
}

void SdlEnableJoystickDebug(void)
{
    g_bSdlJoystickDebug = 1;
}

int SdlJoystickHasEnhancedControls(void)
{
    return g_eSdlJoystickMode != SDL_PORT_JOYSTICK_ORIGINAL;
}

void SdlLogJoystickEvent(const SDL_Event *event)
{
    const char *name;

    if (!g_bSdlJoystickDebug)
        return;

    switch (event->type) {
    case SDL_JOYAXISMOTION:
        printf("SDL joystick %d axis %u = %d\n",
               event->jaxis.which, (unsigned int)event->jaxis.axis,
               event->jaxis.value);
        break;
    case SDL_JOYBUTTONDOWN:
    case SDL_JOYBUTTONUP:
        printf("SDL joystick %d button %u %s\n",
               event->jbutton.which,
               (unsigned int)event->jbutton.button,
               event->type == SDL_JOYBUTTONDOWN ? "down" : "up");
        break;
    case SDL_JOYHATMOTION:
        printf("SDL joystick %d hat %u = 0x%02x\n",
               event->jhat.which, (unsigned int)event->jhat.hat,
               (unsigned int)event->jhat.value);
        break;
    case SDL_CONTROLLERAXISMOTION:
        name = SDL_GameControllerGetStringForAxis(
            (SDL_GameControllerAxis)event->caxis.axis);
        printf("SDL controller %d axis %s (%u) = %d\n",
               event->caxis.which, name != 0 ? name : "unknown",
               (unsigned int)event->caxis.axis,
               event->caxis.value);
        break;
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_CONTROLLERBUTTONUP:
        name = SDL_GameControllerGetStringForButton(
            (SDL_GameControllerButton)event->cbutton.button);
        printf("SDL controller %d button %s (%u) %s\n",
               event->cbutton.which,
               name != 0 ? name : "unknown",
               (unsigned int)event->cbutton.button,
               event->type == SDL_CONTROLLERBUTTONDOWN ? "down" : "up");
        break;
    default:
        return;
    }
    fflush(stdout);
}

static void SdlCloseJoystick(SdlJoystickDevice *device)
{
    SdlCloseJoystickRumble((int)(device - g_aSdlJoystickDevices));
    if (device->controller != 0)
        SDL_GameControllerClose(device->controller);
    else if (device->joystick != 0)
        SDL_JoystickClose(device->joystick);
    device->controller = 0;
    device->joystick = 0;
    device->instanceId = -1;
    device->hatState = SDL_HAT_CENTERED;
    device->secondHatState = SDL_HAT_CENTERED;
    device->triggersHeld = 0;
    device->triggersPressed = 0;
}

static void SdlEnableJoystickGyro(SdlJoystickDevice *device, int enabled)
{
    int found;

    if (device->controller == 0)
        return;
    found = SDL_GameControllerHasSensor(device->controller, SDL_SENSOR_GYRO);
    if (found)
        SDL_GameControllerSetSensorEnabled(device->controller, SDL_SENSOR_GYRO,
                                           enabled ? SDL_TRUE : SDL_FALSE);
    if (g_bSdlJoystickDebug) {
        printf("SDL joystick instance %d gyroscope %s\n", device->instanceId,
               !found ? "missing" : enabled ? "on" : "off");
        fflush(stdout);
    }
}

void SdlEnableJoystickGyros(int enabled)
{
    int slot;

    enabled = enabled != 0;
    if (g_bSdlJoystickGyros == enabled)
        return;
    g_bSdlJoystickGyros = enabled;
    for (slot = 0; slot < 2; slot++)
        SdlEnableJoystickGyro(&g_aSdlJoystickDevices[slot], enabled);
}

static int SdlFindJoystick(SDL_JoystickID instanceId)
{
    int slot;

    slot = 0;
    while (slot < 2) {
        if (g_aSdlJoystickDevices[slot].joystick != 0 &&
            g_aSdlJoystickDevices[slot].instanceId == instanceId)
            return slot;
        slot++;
    }
    return -1;
}

static int SdlFindFreeJoystickSlot(void)
{
    int slot;

    slot = 0;
    while (slot < 2) {
        if (g_aSdlJoystickDevices[slot].joystick == 0)
            return slot;
        slot++;
    }
    return -1;
}

static void SdlOpenJoystick(int deviceIndex)
{
    SDL_GameController *controller;
    SDL_Joystick *joystick;
    SDL_JoystickID instanceId;
    SdlJoystickDevice *device;
    int slot;

    instanceId = SDL_JoystickGetDeviceInstanceID(deviceIndex);
    if (instanceId < 0 || SdlFindJoystick(instanceId) != -1)
        return;
    slot = SdlFindFreeJoystickSlot();
    if (slot == -1)
        return;

    controller = 0;
    joystick = 0;
    if (SDL_IsGameController(deviceIndex) &&
        !SdlPadRawSource()) {
        controller = SDL_GameControllerOpen(deviceIndex);
        if (controller != 0)
            joystick = SDL_GameControllerGetJoystick(controller);
    }
    if (joystick == 0) {
        if (controller != 0)
            SDL_GameControllerClose(controller);
        controller = 0;
        joystick = SDL_JoystickOpen(deviceIndex);
    }
    if (joystick == 0)
        return;

    device = &g_aSdlJoystickDevices[slot];
    device->controller = controller;
    device->joystick = joystick;
    device->instanceId = SDL_JoystickInstanceID(joystick);
    device->hatState = SDL_HAT_CENTERED;
    device->secondHatState = SDL_HAT_CENTERED;
    device->triggersHeld = 0;
    device->triggersPressed = 0;
    if (g_bSdlJoystickGyros)
        SdlEnableJoystickGyro(device, 1);
    SdlOpenJoystickRumble(slot, joystick);
    if (g_bSdlJoystickDebug) {
        const char *name = SDL_JoystickName(joystick);

        printf("SDL joystick slot %d opened: %s, instance %d, %s, "
               "SDL type %d (preference %d), %d axes, %d buttons, %d hats\n",
               slot, name != 0 ? name : "unknown",
               device->instanceId,
               controller != 0 ? "mapped controller" : "raw joystick",
               (int)SDL_JoystickGetType(joystick), SdlJoystickPreference(deviceIndex),
               SDL_JoystickNumAxes(joystick),
               SDL_JoystickNumButtons(joystick),
               SDL_JoystickNumHats(joystick));
        fflush(stdout);
    }
}

static void SdlRefreshJoysticks(void)
{
    SdlJoystickDevice *device;
    int deviceIndex;
    int preference;
    int slot;

    slot = 0;
    while (slot < 2) {
        device = &g_aSdlJoystickDevices[slot];
        if (device->joystick != 0 &&
            SDL_JoystickGetAttached(device->joystick) == SDL_FALSE)
            SdlCloseJoystick(device);
        slot++;
    }

    /* Sticks and gamepads before throttles, wheels and pedals. */
    for (preference = 0; preference < SDL_JOYSTICK_PREFERENCES; preference++) {
        deviceIndex = 0;
        while (deviceIndex < SDL_NumJoysticks() &&
               SdlFindFreeJoystickSlot() != -1) {
            if (SdlJoystickPreference(deviceIndex) == preference)
                SdlOpenJoystick(deviceIndex);
            deviceIndex++;
        }
    }
}

void SdlSetJoystickRetryMode(int enabled)
{
    joystickRetryMode = enabled != 0;
    if (enabled) {
        SdlRefreshJoysticks();
        /* A press SDL has not read yet, as during the fade before a retry
           prompt, would otherwise come after the flush and answer it. */
        SDL_PumpEvents();
        SDL_FlushEvents(SDL_CONTROLLERBUTTONDOWN, SDL_CONTROLLERBUTTONUP);
        SDL_FlushEvents(SDL_JOYBUTTONDOWN, SDL_JOYBUTTONUP);
    }
}

static void SdlSelectSwcJoystick(void)
{
    int slot = nCurrentActiveInputDevice;

    if (slot >= 0 && slot < 2 && g_aSdlJoystickDevices[slot].joystick != NULL)
        return;
    nCurrentActiveInputDevice = -1;
    for (slot = 0; slot < 2; slot++) {
        if (g_aSdlJoystickDevices[slot].joystick != NULL) {
            nCurrentActiveInputDevice = slot;
            break;
        }
    }
}

Sint16 SdlReadJoystickAxis(
    const SdlJoystickDevice *device, int axis)
{
    SDL_GameControllerAxis controllerAxis;

    if (device->joystick == 0)
        return 0;
    if (device->controller != 0) {
        switch (axis) {
        case 0:
            controllerAxis = SDL_CONTROLLER_AXIS_LEFTX;
            break;
        case 1:
            controllerAxis = SDL_CONTROLLER_AXIS_LEFTY;
            break;
        case 2:
            controllerAxis = SDL_CONTROLLER_AXIS_RIGHTX;
            break;
        case 3:
            controllerAxis = SDL_CONTROLLER_AXIS_RIGHTY;
            break;
        default:
            return 0;
        }
        return SDL_GameControllerGetAxis(device->controller,
                                         controllerAxis);
    }
    if (SDL_JoystickNumAxes(device->joystick) <= axis)
        return 0;
    return SDL_JoystickGetAxis(device->joystick, axis);
}

static int SdlReadJoystickButton(
    const SdlJoystickDevice *device, int button)
{
    SDL_GameControllerButton controllerButton;

    if (device->joystick == 0)
        return 0;
    if (device->controller != 0) {
        switch (button) {
        case 0:
            controllerButton = SDL_CONTROLLER_BUTTON_A;
            break;
        case 1:
            controllerButton = SDL_CONTROLLER_BUTTON_B;
            break;
        case 2:
            controllerButton = SDL_CONTROLLER_BUTTON_X;
            break;
        case 3:
            controllerButton = SDL_CONTROLLER_BUTTON_Y;
            break;
        default:
            return 0;
        }
        return SDL_GameControllerGetButton(device->controller,
                                           controllerButton) != 0;
    }
    if (SDL_JoystickNumButtons(device->joystick) <= button)
        return 0;
    return SDL_JoystickGetButton(device->joystick, button) != 0;
}

/* Mapped controllers report LT and RT as axes, 0 to 32767: past half travel
 * a trigger presses, below a quarter it releases. 1 when the latch changed. */
#define SDL_PORT_TRIGGER_PRESS 16384
#define SDL_PORT_TRIGGER_RELEASE 8192

static int SdlLatchTrigger(Uint8 *latch, Uint8 bit, Sint16 value)
{
    if (!(*latch & bit) && value >= SDL_PORT_TRIGGER_PRESS) {
        *latch |= bit;
        return 1;
    }
    if ((*latch & bit) && value < SDL_PORT_TRIGGER_RELEASE) {
        *latch &= (Uint8)~bit;
        return 1;
    }
    return 0;
}

/* In flight RT is a second joystick button 0 (guns, as A) and LT a second
 * button 1 (B: missile, or the original roll/throttle modifier). */
int SdlReadJoystickTrigger(SdlJoystickDevice *device, int button)
{
    Uint8 bit = button == 0 ? 2 : button == 1 ? 1 : 0;

    if (device->controller == 0 || bit == 0)
        return 0;
    SdlLatchTrigger(&device->triggersHeld, bit,
        SDL_GameControllerGetAxis(device->controller, bit == 2 ?
            SDL_CONTROLLER_AXIS_TRIGGERRIGHT : SDL_CONTROLLER_AXIS_TRIGGERLEFT));
    return (device->triggersHeld & bit) != 0;
}

BOOL SdlReadJoystick(unsigned int deviceIndex, JOYINFO *information)
{
    SdlJoystickDevice *device;
    unsigned int buttonState;
    int buttonIndex;

    if (deviceIndex >= 2)
        return FALSE;
    g_bSdlJoystickInputStarted = 1;
    SDL_JoystickUpdate();
    SdlRefreshJoysticks();
    device = &g_aSdlJoystickDevices[deviceIndex];
    if (device->joystick == 0)
        return FALSE;

    information->wXpos =
        (SdlReadJoystickAxis(device, 0) + 32768);
    information->wYpos =
        (SdlReadJoystickAxis(device, 1) + 32768);
    information->wZpos = 0;
    buttonState = 0;
    if (pCurrentEventManagerPump == get_player_input &&
        g_eSdlJoystickMode != SDL_PORT_JOYSTICK_ORIGINAL) {
        if (SdlPadBindingsActive()) {
            if (SdlPadFiresGuns(device))
                buttonState = JOY_BUTTON1;
        } else if (SdlReadJoystickButton(device, 0) || SdlReadJoystickTrigger(device, 0))
            buttonState = JOY_BUTTON1;
    } else {
        buttonIndex = 0;
        while (buttonIndex < 2) {
            if (SdlReadJoystickButton(device, buttonIndex) ||
                (pCurrentEventManagerPump == get_player_input &&
                 SdlReadJoystickTrigger(device, buttonIndex)))
                buttonState |= 1U << buttonIndex;
            buttonIndex++;
        }
    }
    if (deviceIndex != 0)
        buttonState <<= 2;
    information->wButtons = buttonState;
    return TRUE;
}

static int SdlControllerHasAxis(
    const SdlJoystickDevice *device, SDL_GameControllerAxis axis)
{
    SDL_GameControllerButtonBind binding;

    binding = SDL_GameControllerGetBindForAxis(device->controller, axis);
    return binding.bindType != SDL_CONTROLLER_BINDTYPE_NONE;
}

int SdlReadExtraJoystickAxes(Sint16 *first, Sint16 *second)
{
    SdlJoystickDevice *device;
    SdlJoystickDevice *other;
    int activeSlot;

    activeSlot = nCurrentActiveInputDevice;
    if (activeSlot < 0 || activeSlot >= 2)
        return 0;
    device = &g_aSdlJoystickDevices[activeSlot];
    if (device->joystick == 0)
        return 0;

    if (device->controller != 0) {
        if (SdlControllerHasAxis(
                device, SDL_CONTROLLER_AXIS_RIGHTX)) {
            *first = SdlReadJoystickAxis(device, 2);
            if (SdlControllerHasAxis(
                    device, SDL_CONTROLLER_AXIS_RIGHTY)) {
                *second = SdlReadJoystickAxis(device, 3);
                return 2;
            }
            return 1;
        }
    } else if (SDL_JoystickNumAxes(device->joystick) >= 3) {
        *first = SdlReadJoystickAxis(device, 2);
        if (SDL_JoystickNumAxes(device->joystick) >= 4) {
            *second = SdlReadJoystickAxis(device, 3);
            return 2;
        }
        return 1;
    }

    other = &g_aSdlJoystickDevices[activeSlot == 0 ? 1 : 0];
    if (other->joystick == 0)
        return 0;
    *first = SdlReadJoystickAxis(other, 0);
    *second = SdlReadJoystickAxis(other, 1);
    return 2;
}

/* The extra axes, and SWC's stick, read like WC1's stick without j.cal. */
short SdlNormalizeFlightAxis(Sint16 raw)
{
    SdlJoystickAxis axis;
    int position;

    SdlDefaultJoystickAxis(&axis);
    position = SdlShapeJoystickPosition(&axis, raw + 32768, g_nSdlJoystickDeadZone);
    return (short)SdlJoystickAxisStep(&axis, position,
                                      SdlJoystickDeadZoneSteps(g_nSdlJoystickDeadZone));
}

int SdlReadSwcJoystickFlightSample(InputDeviceSample *sample)
{
    SdlJoystickDevice *device;
    int button;

    SDL_zero(*sample);
    SDL_JoystickUpdate();
    SdlRefreshJoysticks();
    SdlSelectSwcJoystick();
    if (nCurrentActiveInputDevice < 0)
        return 0;
    device = &g_aSdlJoystickDevices[nCurrentActiveInputDevice];
    sample->x = SdlNormalizeFlightAxis(SdlReadJoystickAxis(device, 0));
    sample->y = SdlNormalizeFlightAxis(SdlReadJoystickAxis(device, 1));
    for (button = 0; button < 4; button++) {
        if (SdlReadJoystickButton(device, button) || SdlReadJoystickTrigger(device, button))
            sample->buttons |= 1U << button;
    }
    /* The shared enhanced axis layouts consume this normalized sample.
     * SWC never had j.cal; SDL's full range stands in for a calibration. */
    aInputDevSamples[nCurrentActiveInputDevice] = *sample;
    return 1;
}

/* The speed a throttle asks for at a position from 0, stopped, to 65535,
 * full speed. */
void SdlApplyThrottlePosition(unsigned int position)
{
    int maximumSpeed;
    int targetSpeed;

    maximumSpeed = asShipMaximumSpeedArray[0] << 8;
    targetSpeed = (int)(((int64_t)position * maximumSpeed) / 65535);
    celerate(0, targetSpeed - anShipSpeed[0]);
}

/* A throttle axis gives full speed at its forward end, SDL's negative one. */
static void SdlApplyLinearThrottle(Sint16 raw)
{
    SdlApplyThrottlePosition((unsigned int)(32767 - raw));
}

int SdlClampTurn(int turn)
{
    return turn < -9 ? -9 : turn > 9 ? 9 : turn;
}

/* A full push turns at the mouse's usual top step, its threshold tables'
   last band before the view's edge, instead of 9; rounding keeps a small
   push turning. */
#define SDL_JOYSTICK_MOUSE_TURN_STEP 5

short SdlScaleJoystickTurn(short step)
{
    int sign = step < 0 ? -1 : 1;

    if (!g_bSdlJoystickMouseTurning)
        return step;
    return (short)(sign * ((sign * step * SDL_JOYSTICK_MOUSE_TURN_STEP + 4) / 9));
}

void SdlApplyJoystickFlightControls(void)
{
    InputDeviceSample *sample;
    SdlJoystickMode mode;
    Sint16 firstRaw;
    Sint16 secondRaw;
    short first;
    short second;
    int activeSlot;
    int axisCount;

    g_bSdlJoystickSpaceflightActive = 1;
    mode = g_eSdlJoystickMode;
    if (mode == SDL_PORT_JOYSTICK_CUSTOM && SdlSwcFlightActive())
        mode = SDL_PORT_JOYSTICK_FOUR_BUTTON_FOUR_AXIS;
    if ((pCurrentEventManagerPump != get_player_input && !SdlSwcFlightActive()) ||
        mode == SDL_PORT_JOYSTICK_ORIGINAL) {
        SdlUpdateJoystickRumble();
        return;
    }
    activeSlot = nCurrentActiveInputDevice;
    if (activeSlot < 0 || activeSlot >= 2) {
        SdlUpdateJoystickRumble();
        return;
    }
    if (mode == SDL_PORT_JOYSTICK_CUSTOM) {
        SdlApplyPadFlightControls(&g_aSdlJoystickDevices[activeSlot]);
        SdlUpdateJoystickRumble();
        return;
    }
    sample = &aInputDevSamples[activeSlot];
    if (SdlReadJoystickButton(
            &g_aSdlJoystickDevices[activeSlot], 2))
        your_afterburner();
    SdlUpdateJoystickRumble();

    if (mode == SDL_PORT_JOYSTICK_FOUR_BUTTON_TWO_AXIS) {
        if (SdlReadJoystickButton(
                &g_aSdlJoystickDevices[activeSlot], 3)) {
            g_bSdlTwoAxisModifierActive = 1;
            stRotationInput.y = 0;
            stRotationInput.x = 0;
            stRotationInput.z = sample->x;
            accelerate(-(sample->y / 2));
        } else if (g_bSdlTwoAxisModifierActive) {
            g_bSdlTwoAxisModifierActive = 0;
            stRotationInput.z = 0;
            stRotationInput.y = SdlScaleJoystickTurn(sample->x);
            stRotationInput.x = SdlScaleJoystickTurn((short)-sample->y);
        }
        return;
    }

    axisCount = SdlReadExtraJoystickAxes(&firstRaw, &secondRaw);
    if (axisCount == 0)
        return;
    first = SdlNormalizeFlightAxis(firstRaw);
    second = axisCount > 1 ? SdlNormalizeFlightAxis(secondRaw) : 0;

    switch (g_eSdlJoystickAxesMode) {
    case SDL_PORT_JOYSTICK_AXES_TWIN_STICK_ROLL:
        stRotationInput.z = first;
        if (axisCount > 1)
            accelerate(-(second / 2));
        break;
    case SDL_PORT_JOYSTICK_AXES_TWIN_STICK_YAW:
        stRotationInput.z = sample->x;
        stRotationInput.y = SdlScaleJoystickTurn(first);
        if (axisCount > 1)
            accelerate(-(second / 2));
        break;
    case SDL_PORT_JOYSTICK_AXES_HOTAS_YAW:
        stRotationInput.z = sample->x;
        stRotationInput.y = SdlScaleJoystickTurn(first);
        if (axisCount > 1)
            SdlApplyLinearThrottle(secondRaw);
        break;
    case SDL_PORT_JOYSTICK_AXES_HOTAS_ROLL:
        stRotationInput.z = first;
        if (axisCount > 1)
            SdlApplyLinearThrottle(secondRaw);
        break;
    case SDL_PORT_JOYSTICK_AXES_LINEAR_THROTTLE:
        if (axisCount > 1 &&
            g_aSdlJoystickDevices[activeSlot].controller != 0)
            SdlApplyLinearThrottle(secondRaw);
        else
            SdlApplyLinearThrottle(firstRaw);
        break;
    case SDL_PORT_JOYSTICK_AXES_RUDDER_YAW:
        stRotationInput.z = sample->x;
        stRotationInput.y = SdlScaleJoystickTurn(first);
        break;
    case SDL_PORT_JOYSTICK_AXES_RUDDER_ROLL:
        stRotationInput.z = first;
        break;
    }
}

int SdlSpaceflightInputActive(void)
{
    return g_bSdlJoystickSpaceflightActive &&
        pCurrentEventManagerPump == get_player_input && !SdlSwcFlightActive();
}

/* The pitch and yaw the stick gives the next step, without changing input
   state, for Smooth spaceflight's pilot hand (issue #34). 0 when the stick
   does not steer. */
int SdlLiveJoystickSteering(short *pitch, short *yaw)
{
    SdlJoystickDevice *device;
    InputDeviceSample sample;
    SdlJoystickMode mode;
    Sint16 firstRaw;
    Sint16 secondRaw;
    Uint8 triggersHeld;
    int steered;
    int slot;
    short x;
    short y;

    slot = nCurrentActiveInputDevice;
    mode = g_eSdlJoystickMode;
    if (slot < 0 || slot >= 2 || !SdlSpaceflightInputActive())
        return 0;
    device = &g_aSdlJoystickDevices[slot];
    if (device->joystick == 0 || nCurrentJoystickLeftScale == 0 ||
        nJoystickRightScale == 0 || nJoystickUpScale == 0 ||
        nJoystickDownScaleValue == 0)
        return 0;
    SDL_JoystickUpdate();
    SDL_zero(sample);
    sample.x = SdlReadJoystickAxis(device, 0) + 32768;
    sample.y = SdlReadJoystickAxis(device, 1) + 32768;
    SdlShapeJoystickDeadZone(&sample);
    if (sample.x < nStickMinimumPositionX)
        sample.x = nStickMinimumPositionX;
    if (sample.x > nStickMaxX)
        sample.x = nStickMaxX;
    if (sample.y < nStickMinimumPositionY)
        sample.y = nStickMinimumPositionY;
    if (sample.y > nStickMaxY)
        sample.y = nStickMaxY;
    x = 0;
    y = 0;
    if (sample.x < nJoystickCentreX) {
        x = (short)(((int)nJoystickCentreX - sample.x) /
                    nCurrentJoystickLeftScale);
        x = nJoystickHorizontalDeadZone < x ? (short)-x : 0;
    } else if (sample.x > nJoystickCentreX) {
        x = (short)((sample.x - (int)nJoystickCentreX) / nJoystickRightScale);
        if (x <= nJoystickHorizontalDeadZone)
            x = 0;
    }
    if (sample.y < nJoystickCentreY) {
        y = (short)(((int)nJoystickCentreY - sample.y) / nJoystickUpScale);
        y = nJoystickVertDeadZoneValue < y ? (short)-y : 0;
    } else if (sample.y > nJoystickCentreY) {
        y = (short)((sample.y - (int)nJoystickCentreY) /
                    nJoystickDownScaleValue);
        if (y <= nJoystickVertDeadZoneValue)
            y = 0;
    }

    /* Reading the triggers moves their latch; the step's own reads must
       find it as they left it. */
    triggersHeld = device->triggersHeld;
    steered = 0;
    if (mode == SDL_PORT_JOYSTICK_CUSTOM) {
        steered = SdlLivePadSteering(device, x, y, pitch, yaw);
    } else if (mode == SDL_PORT_JOYSTICK_FOUR_BUTTON_TWO_AXIS &&
               SdlReadJoystickButton(device, 3)) {
        /* The stick rolls and changes speed instead. */
        *pitch = 0;
        *yaw = 0;
        steered = 1;
    } else if (mode != SDL_PORT_JOYSTICK_ORIGINAL ||
               !(SdlReadJoystickButton(device, 1) ||
                 SdlReadJoystickTrigger(device, 1)) ||
               aeSpecialManeuvers[0] == SPECIAL_MANEUVER_AFTERBURNER) {
        /* player_input steers with the stick while it is off centre and
           once more as it comes back to centre. */
        if (x != 0 || y != 0 || stPreviousFlightInput.x != 0 ||
            stPreviousFlightInput.y != 0 ||
            (mode == SDL_PORT_JOYSTICK_FOUR_BUTTON_TWO_AXIS &&
             g_bSdlTwoAxisModifierActive)) {
            *yaw = SdlScaleJoystickTurn(x);
            *pitch = SdlScaleJoystickTurn((short)-y);
            steered = 1;
        }
        /* A rudder or a second stick's yaw replaces the stick's. */
        if (mode == SDL_PORT_JOYSTICK_FOUR_BUTTON_FOUR_AXIS &&
            (g_eSdlJoystickAxesMode == SDL_PORT_JOYSTICK_AXES_TWIN_STICK_YAW ||
             g_eSdlJoystickAxesMode == SDL_PORT_JOYSTICK_AXES_HOTAS_YAW ||
             g_eSdlJoystickAxesMode == SDL_PORT_JOYSTICK_AXES_RUDDER_YAW) &&
            SdlReadExtraJoystickAxes(&firstRaw, &secondRaw) != 0) {
            *yaw = SdlScaleJoystickTurn(SdlNormalizeFlightAxis(firstRaw));
            steered = 1;
        }
    }
    device->triggersHeld = triggersHeld;
    return steered;
}

void SdlEndJoystickSpaceflight(void)
{
    g_bSdlJoystickSpaceflightActive = 0;
    g_bSdlTwoAxisModifierActive = 0;
    SdlEndPadFlight();
    SdlEndJoystickRumble();
    SdlEnableJoystickGyros(0);
}

static int SdlControllerButtonIndex(int button)
{
    int source = SdlPadSource();

    if (g_eSdlJoystickMode == SDL_PORT_JOYSTICK_CUSTOM &&
        (source == SDL_PAD_SOURCE_STEAM_DECK || source == SDL_PAD_SOURCE_STEAM_CONTROLLER) &&
        button >= SDL_CONTROLLER_BUTTON_PADDLE1 && button <= SDL_CONTROLLER_BUTTON_PADDLE4)
        return SdlPresetPaddleControl(source, button - SDL_CONTROLLER_BUTTON_PADDLE1);
    switch ((SDL_GameControllerButton)button) {
    case SDL_CONTROLLER_BUTTON_A:
        return SDL_PORT_JOYSTICK_BUTTON_A;
    case SDL_CONTROLLER_BUTTON_B:
        return SDL_PORT_JOYSTICK_BUTTON_B;
    case SDL_CONTROLLER_BUTTON_X:
        return SDL_PORT_JOYSTICK_BUTTON_X;
    case SDL_CONTROLLER_BUTTON_Y:
        return SDL_PORT_JOYSTICK_BUTTON_Y;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
        return SDL_PORT_JOYSTICK_BUTTON_LEFT_SHOULDER;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
        return SDL_PORT_JOYSTICK_BUTTON_RIGHT_SHOULDER;
    case SDL_CONTROLLER_BUTTON_BACK:
        return SDL_PORT_JOYSTICK_BUTTON_BACK;
    case SDL_CONTROLLER_BUTTON_START:
        return SDL_PORT_JOYSTICK_BUTTON_START;
    case SDL_CONTROLLER_BUTTON_LEFTSTICK:
        return SDL_PORT_JOYSTICK_BUTTON_LEFT_STICK;
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK:
        return SDL_PORT_JOYSTICK_BUTTON_RIGHT_STICK;
    case SDL_CONTROLLER_BUTTON_DPAD_UP:
        return SDL_PORT_JOYSTICK_BUTTON_DPAD_UP;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
        return SDL_PORT_JOYSTICK_BUTTON_DPAD_DOWN;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
        return SDL_PORT_JOYSTICK_BUTTON_DPAD_LEFT;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
        return SDL_PORT_JOYSTICK_BUTTON_DPAD_RIGHT;
    default:
        return -1;
    }
}

void SdlQueueScanCodePress(unsigned short scanCode)
{
    /* player_input samples one transition before consuming the remaining
       queue, so lead with the release for this impulse. */
    QueueInputEvent(INPUT_EVENT_KEY_UP, 0, 0, scanCode, 0, 0, 0);
    QueueInputEvent(INPUT_EVENT_KEY_DOWN, 0, 0, scanCode, 0, 0, 0);
}

int SdlGetCommunicationMenuSelection(void)
{
    if (nCommMenuChoiceCount <= 0) {
        g_nSdlCommunicationMenuSelection = 0;
        return -1;
    }
    if (nCommMenuReuseMode == 0 ||
        g_nSdlCommunicationMenuSelection >=
            nCommMenuChoiceCount)
        g_nSdlCommunicationMenuSelection = 0;
    return g_nSdlCommunicationMenuSelection;
}

static int SdlHandleCommunicationDpad(int button)
{
    int selection;

    if (get_mode(1) != 4)
        return 0;
    selection = SdlGetCommunicationMenuSelection();
    switch ((SdlJoystickButton)button) {
    case SDL_PORT_JOYSTICK_BUTTON_DPAD_UP:
        if (selection != -1) {
            if (selection == 0)
                selection = nCommMenuChoiceCount;
            g_nSdlCommunicationMenuSelection = selection - 1;
            InvalidateVduMode(1);
        }
        return 1;
    case SDL_PORT_JOYSTICK_BUTTON_DPAD_DOWN:
        if (selection != -1) {
            selection++;
            if (selection >= nCommMenuChoiceCount)
                selection = 0;
            g_nSdlCommunicationMenuSelection = selection;
            InvalidateVduMode(1);
        }
        return 1;
    case SDL_PORT_JOYSTICK_BUTTON_DPAD_LEFT:
        SdlQueueScanCodePress(SCAN_ESCAPE);
        return 1;
    case SDL_PORT_JOYSTICK_BUTTON_DPAD_RIGHT:
        if (selection != -1)
            SdlQueueScanCodePress(
                (selection + SCAN_1));
        return 1;
    default:
        return 0;
    }
}

static unsigned short SdlFlightScanCodeForButton(int button)
{
    switch ((SdlJoystickButton)button) {
    case SDL_PORT_JOYSTICK_BUTTON_B:
        return SCAN_RETURN;
    case SDL_PORT_JOYSTICK_BUTTON_Y:
        /* SWC reads the Custom mode as the four-axis layout. */
        if (g_eSdlJoystickMode == SDL_PORT_JOYSTICK_FOUR_BUTTON_FOUR_AXIS ||
            g_eSdlJoystickMode == SDL_PORT_JOYSTICK_CUSTOM)
            return SCAN_T;
        break;
    case SDL_PORT_JOYSTICK_BUTTON_LEFT_SHOULDER:
        return SCAN_G;
    case SDL_PORT_JOYSTICK_BUTTON_RIGHT_SHOULDER:
        return SCAN_W;
    case SDL_PORT_JOYSTICK_BUTTON_LEFT_TRIGGER:
    case SDL_PORT_JOYSTICK_BUTTON_LEFT_STICK:
        return SCAN_N;
    case SDL_PORT_JOYSTICK_BUTTON_RIGHT_TRIGGER:
    case SDL_PORT_JOYSTICK_BUTTON_RIGHT_STICK:
        return SCAN_A;
    case SDL_PORT_JOYSTICK_BUTTON_DPAD_UP:
        return SCAN_BACKSLASH;
    case SDL_PORT_JOYSTICK_BUTTON_DPAD_DOWN:
        return SCAN_BACKSPACE;
    case SDL_PORT_JOYSTICK_BUTTON_DPAD_LEFT:
        return SCAN_C;
    case SDL_PORT_JOYSTICK_BUTTON_DPAD_RIGHT:
        return SCAN_L;
    default:
        break;
    }
    return 0;
}

/* The View button cycles the views of F1-F5. F1 is sent only from another
 * view: in the front view it turns the cockpit off. */
void SdlCycleFlightView(void)
{
    unsigned short scanCode;

    switch (nCameraViewMode) {
    case 0:
        scanCode = SCAN_F2;
        break;
    case 2:
        scanCode = SCAN_F3;
        break;
    case 1:
        scanCode = SCAN_F4;
        break;
    case 3:
        scanCode = SCAN_F5;
        break;
    default:
        scanCode = SCAN_F1;
        bF1KeyLatch = 1;
        break;
    }
    SdlQueueScanCodePress(scanCode);
}

static int SdlJoystickSpaceflightActive(void)
{
    return g_bSdlJoystickSpaceflightActive &&
        pCurrentEventManagerPump == get_player_input &&
        nArcadeState == 0;
}

static int SdlControllerMapsRawButton(
    const SdlJoystickDevice *device, int rawButton)
{
    SDL_GameControllerButtonBind binding;
    int controllerButton;

    controllerButton = 0;
    while (controllerButton < SDL_CONTROLLER_BUTTON_MAX) {
        binding = SDL_GameControllerGetBindForButton(
            device->controller,
            (SDL_GameControllerButton)controllerButton);
        if (binding.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON &&
            binding.value.button == rawButton)
            return 1;
        controllerButton++;
    }
    return 0;
}

void SdlTranslateSwcJoystickEvent(SDL_Event *event, int flight)
{
    SdlJoystickDevice *device;
    SDL_JoystickID instance;
    SDL_Keycode key = SDLK_UNKNOWN;
    Uint32 timestamp = event->common.timestamp;
    Uint8 hatPressed;
    unsigned short scanCode = 0;
    Uint16 modifiers = KMOD_NONE;
    int controller = event->type == SDL_CONTROLLERBUTTONDOWN ||
                     event->type == SDL_CONTROLLERBUTTONUP;
    int pressed;
    int button;
    int selection;
    int slot;

    if (event->type == SDL_CONTROLLERAXISMOTION) {
        /* In flight RT presses A and LT presses B; the sticks are polled. */
        Uint8 bit = event->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT ? 2 :
            event->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? 1 : 0;

        if (bit == 0)
            return;
        instance = event->caxis.which;
        slot = SdlFindJoystick(instance);
        if (slot < 0 || g_aSdlJoystickDevices[slot].controller == NULL ||
            !SdlLatchTrigger(&g_aSdlJoystickDevices[slot].triggersPressed, bit,
                             event->caxis.value) ||
            !flight || joystickRetryMode) {
            event->type = 0;
            return;
        }
        pressed = (g_aSdlJoystickDevices[slot].triggersPressed & bit) != 0;
        event->type = pressed ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
        event->cbutton.which = instance;
        event->cbutton.button = bit == 2 ? SDL_CONTROLLER_BUTTON_A : SDL_CONTROLLER_BUTTON_B;
        event->cbutton.state = pressed ? SDL_PRESSED : SDL_RELEASED;
        controller = 1;
    }
    instance = controller ? event->cbutton.which :
        event->type == SDL_JOYHATMOTION ? event->jhat.which : event->jbutton.which;
    SdlRefreshJoysticks();
    if (!joystickRetryMode)
        SdlSelectSwcJoystick();
    slot = SdlFindJoystick(instance);
    if (slot < 0 || (!joystickRetryMode && slot != nCurrentActiveInputDevice)) {
        event->type = 0;
        return;
    }
    device = &g_aSdlJoystickDevices[slot];
    if (event->type == SDL_JOYHATMOTION) {
        if (device->controller != NULL || event->jhat.hat != 0) {
            event->type = 0;
            return;
        }
        hatPressed = (event->jhat.value & ~device->hatState);
        device->hatState = event->jhat.value;
        pressed = 1;
        if (hatPressed & SDL_HAT_UP)
            button = SDL_PORT_JOYSTICK_BUTTON_DPAD_UP;
        else if (hatPressed & SDL_HAT_DOWN)
            button = SDL_PORT_JOYSTICK_BUTTON_DPAD_DOWN;
        else if (hatPressed & SDL_HAT_LEFT)
            button = SDL_PORT_JOYSTICK_BUTTON_DPAD_LEFT;
        else if (hatPressed & SDL_HAT_RIGHT)
            button = SDL_PORT_JOYSTICK_BUTTON_DPAD_RIGHT;
        else {
            event->type = 0;
            return;
        }
    } else if (controller) {
        if (device->controller == NULL) {
            event->type = 0;
            return;
        }
        button = SdlControllerButtonIndex(event->cbutton.button);
        pressed = event->type == SDL_CONTROLLERBUTTONDOWN;
    } else {
        button = event->jbutton.button;
        pressed = event->type == SDL_JOYBUTTONDOWN;
        if (device->controller != NULL && SdlControllerMapsRawButton(device, button)) {
            event->type = 0;
            return;
        }
    }
    if (joystickRetryMode) {
        if (button == SDL_PORT_JOYSTICK_BUTTON_A)
            key = SDLK_RETURN;
        else if (button == SDL_PORT_JOYSTICK_BUTTON_B ||
                 button == SDL_PORT_JOYSTICK_BUTTON_BACK)
            key = SDLK_ESCAPE;
        else if (button == SDL_PORT_JOYSTICK_BUTTON_X)
            key = SDLK_c;
    } else if (button == SDL_PORT_JOYSTICK_BUTTON_BACK) {
        /* In flight View steps through the views of F1-F3: cockpit, battle
           and chase, then cockpit again. Elsewhere it is Escape. */
        if (!flight)
            key = SDLK_ESCAPE;
        else if (pressed)
            key = nCameraViewMode == 0 ? SDLK_F2 : nCameraViewMode == 14 ? SDLK_F3 : SDLK_F1;
    } else if (button == SDL_PORT_JOYSTICK_BUTTON_START) {
        /* Start pauses with the Actions menu's Cmd-P. */
        key = SDLK_p;
#ifdef __APPLE__
        modifiers = KMOD_GUI;
#else
        modifiers = KMOD_CTRL;
#endif
    }
    else if (button == SDL_PORT_JOYSTICK_BUTTON_A)
        key = flight ? SDLK_SPACE : SDLK_RETURN;
    else if (!flight) {
        switch ((SdlJoystickButton)button) {
        case SDL_PORT_JOYSTICK_BUTTON_B: key = SDLK_ESCAPE; break;
        case SDL_PORT_JOYSTICK_BUTTON_X: key = SDLK_SPACE; break;
        case SDL_PORT_JOYSTICK_BUTTON_DPAD_UP: key = SDLK_UP; break;
        case SDL_PORT_JOYSTICK_BUTTON_DPAD_DOWN: key = SDLK_DOWN; break;
        case SDL_PORT_JOYSTICK_BUTTON_DPAD_LEFT: key = SDLK_LEFT; break;
        case SDL_PORT_JOYSTICK_BUTTON_DPAD_RIGHT: key = SDLK_RIGHT; break;
        default: break;
        }
    } else if (SdlJoystickHasEnhancedControls()) {
        if (IsCommChoiceMenuOpen() && button >= SDL_PORT_JOYSTICK_BUTTON_DPAD_UP &&
            button <= SDL_PORT_JOYSTICK_BUTTON_DPAD_RIGHT) {
            selection = SdlGetCommunicationMenuSelection();
            if (pressed && selection >= 0) {
                if (button == SDL_PORT_JOYSTICK_BUTTON_DPAD_UP)
                    g_nSdlCommunicationMenuSelection =
                        (selection + nCommMenuChoiceCount - 1) % nCommMenuChoiceCount;
                else if (button == SDL_PORT_JOYSTICK_BUTTON_DPAD_DOWN)
                    g_nSdlCommunicationMenuSelection = (selection + 1) % nCommMenuChoiceCount;
                else if (button == SDL_PORT_JOYSTICK_BUTTON_DPAD_RIGHT)
                    scanCode = (selection + SCAN_1);
            }
            if (button == SDL_PORT_JOYSTICK_BUTTON_DPAD_LEFT)
                key = SDLK_c;
        } else {
            scanCode = SdlFlightScanCodeForButton(button);
        }
        if (scanCode >= SCAN_1 && scanCode <= SCAN_7)
            key = SDLK_1 + scanCode - SCAN_1;
        else {
            switch (scanCode) {
            case SCAN_BACKSPACE: key = SDLK_BACKSPACE; break;
            case SCAN_W: key = SDLK_w; break;
            case SCAN_T: key = SDLK_t; break;
            case SCAN_RETURN: key = SDLK_RETURN; break;
            case SCAN_A: key = SDLK_a; break;
            case SCAN_G: key = SDLK_g; break;
            case SCAN_L: key = SDLK_l; break;
            case SCAN_BACKSLASH: key = SDLK_BACKSLASH; break;
            case SCAN_C: key = SDLK_c; break;
            case SCAN_N: key = SDLK_n; break;
            default: break;
            }
        }
    }
    SDL_zero(*event);
    if (key != SDLK_UNKNOWN) {
        event->type = pressed ? SDL_KEYDOWN : SDL_KEYUP;
        event->key.timestamp = timestamp;
        event->key.state = pressed ? SDL_PRESSED : SDL_RELEASED;
        event->key.keysym.sym = key;
        event->key.keysym.scancode = SDL_GetScancodeFromKey(key);
        event->key.keysym.mod = modifiers;
    }
}

void SdlHandleJoystickButtonEvent(SDL_JoystickID instanceId,
                                      int button, int pressed,
                                      int controllerEvent)
{
    SdlJoystickDevice *device;
    unsigned short eventType;
    unsigned short scanCode;
    int spaceflightActive;
    int custom;
    int slot;

    slot = SdlFindJoystick(instanceId);
    if (slot == -1 || (!joystickRetryMode && slot != nCurrentActiveInputDevice))
        return;
    device = &g_aSdlJoystickDevices[slot];
    if (controllerEvent) {
        if (device->controller == 0)
            return;
        button = SdlControllerButtonIndex(button);
    } else if (device->controller != 0 &&
               SdlControllerMapsRawButton(device, button)) {
        return;
    }

    if (joystickRetryMode) {
        if (pressed) {
            if (button == SDL_PORT_JOYSTICK_BUTTON_A)
                QueueInputEvent(INPUT_EVENT_KEY_DOWN, 0, 0, VK_RETURN, 0, 0, 0);
            else if (button == SDL_PORT_JOYSTICK_BUTTON_B ||
                     button == SDL_PORT_JOYSTICK_BUTTON_BACK)
                QueueInputEvent(INPUT_EVENT_KEY_DOWN, 0, 0, VK_ESCAPE, 0, 0, 0);
            else if (button == SDL_PORT_JOYSTICK_BUTTON_X)
                QueueInputEvent(INPUT_EVENT_KEY_DOWN, 0, 0, 'C', 0, 0, 0);
        }
        return;
    }

    spaceflightActive = SdlJoystickSpaceflightActive();
    custom = spaceflightActive && g_eSdlJoystickMode == SDL_PORT_JOYSTICK_CUSTOM;
    if (custom && !SdlPadDeviceControl(device,
            device->controller != 0 ? 0 : SDL_PAD_STICK_BUTTON))
        return;
    /* There another joystick's buttons are its own, by number, and
       SdlHandleJoystickHatEvent binds its hats. */
    if (custom && device->controller == 0 && !controllerEvent) {
        if (pressed && button < SDL_PAD_STICK_BUTTONS)
            SdlPressPadControl(SDL_PAD_STICK_BUTTON + button);
        return;
    }
    eventType = pressed ? INPUT_EVENT_KEY_DOWN : INPUT_EVENT_KEY_UP;
    if (button == SDL_PORT_JOYSTICK_BUTTON_BACK) {
        /* View cycles the views in flight; elsewhere it is Escape. */
        if (spaceflightActive) {
            if (pressed && custom)
                SdlPressPadControl(button);
            else if (pressed)
                SdlCycleFlightView();
            return;
        }
        if (pressed)
            bEscapePressedFlag = 1;
        if (bKeyEventQueueEnabled != 0)
            QueueInputEvent(eventType, 0, 0, VK_ESCAPE, 0, 0, 0);
        QueueInputEvent(eventType, 0, 0, SCAN_ESCAPE, 0, 0, 0);
        return;
    }
    if (button == SDL_PORT_JOYSTICK_BUTTON_START) {
        /* It pauses in flight and in the endings. */
        if (pressed && custom)
            SdlPressPadControl(button);
        else if ((spaceflightActive || SdlScenePumpActive()) && pressed)
            SdlQueueScanCodePress(SCAN_P);
        return;
    }
    if (!pressed)
        return;
    if (button == SDL_PORT_JOYSTICK_BUTTON_Y &&
        !spaceflightActive && bKeyEventQueueEnabled != 0) {
        QueueInputEvent(INPUT_EVENT_KEY_DOWN, 0, 0, 'Y', 0, 0, 0);
        QueueInputEvent(INPUT_EVENT_KEY_DOWN, 0, 0, SCAN_Y, 0, 0, 0);
        return;
    }
    if (!spaceflightActive ||
        g_eSdlJoystickMode == SDL_PORT_JOYSTICK_ORIGINAL)
        return;

    if (SdlHandleCommunicationDpad(button))
        return;
    if (custom) {
        SdlPressPadControl(button);
        return;
    }
    scanCode = SdlFlightScanCodeForButton(button);
    if (scanCode == 0)
        return;
    if (g_bSdlJoystickDebug) {
        printf("SDL joystick action button %d -> scan 0x%02x\n",
               button, (unsigned int)scanCode);
        fflush(stdout);
    }
    SdlQueueScanCodePress(scanCode);
}

/* Mapped controllers' trigger axes: in flight RT presses A and LT presses
 * B, as SdlReadJoystick also polls them. Elsewhere A and B events do
 * nothing; the retry prompt takes no triggers. */
void SdlHandleJoystickTriggerEvent(SDL_JoystickID instanceId, Uint8 axis,
                                   Sint16 value)
{
    SdlJoystickDevice *device;
    Uint8 bit;
    int slot;

    bit = axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT ? 2 :
        axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? 1 : 0;
    slot = SdlFindJoystick(instanceId);
    if (bit == 0 || slot == -1)
        return;
    device = &g_aSdlJoystickDevices[slot];
    if (device->controller == 0 ||
        !SdlLatchTrigger(&device->triggersPressed, bit, value) || joystickRetryMode)
        return;
    /* The Custom mode's triggers are buttons of their own in flight, or
       axes that SdlApplyPadFlightControls reads. */
    if (g_eSdlJoystickMode == SDL_PORT_JOYSTICK_CUSTOM && SdlJoystickSpaceflightActive()) {
        if ((device->triggersPressed & bit) != 0 && slot == nCurrentActiveInputDevice)
            SdlPressPadControl(bit == 2 ? SDL_PAD_RIGHT_TRIGGER : SDL_PAD_LEFT_TRIGGER);
        return;
    }
    SdlHandleJoystickButtonEvent(instanceId,
        bit == 2 ? SDL_CONTROLLER_BUTTON_A : SDL_CONTROLLER_BUTTON_B,
        (device->triggersPressed & bit) != 0, 1);
}

void SdlHandleJoystickHatEvent(SDL_JoystickID instanceId,
                                  Uint8 hat, Uint8 value)
{
    static const Uint8 directions[4] = {
        SDL_HAT_UP, SDL_HAT_DOWN, SDL_HAT_LEFT, SDL_HAT_RIGHT
    };
    SdlJoystickDevice *device;
    Uint8 *state;
    Uint8 pressed;
    int direction;
    int slot;

    slot = SdlFindJoystick(instanceId);
    if (slot == -1 || slot != nCurrentActiveInputDevice ||
        hat >= SDL_PAD_STICK_HATS)
        return;
    device = &g_aSdlJoystickDevices[slot];
    if (device->controller != 0)
        return;

    state = hat == 0 ? &device->hatState : &device->secondHatState;
    pressed = (value & ~*state);
    *state = value;
    /* The Custom mode's flight binds both hats' directions; the first hat
       still chooses in the communications display. */
    if (g_eSdlJoystickMode == SDL_PORT_JOYSTICK_CUSTOM && SdlJoystickSpaceflightActive() &&
        !joystickRetryMode) {
        if (!SdlPadDeviceControl(device, SDL_PAD_STICK_HAT))
            return;
        for (direction = 0; direction < 4; direction++) {
            if ((pressed & directions[direction]) == 0 ||
                (hat == 0 && SdlHandleCommunicationDpad(SDL_PORT_JOYSTICK_BUTTON_DPAD_UP + direction)))
                continue;
            SdlPressPadControl(SDL_PAD_STICK_HAT + hat * 4 + direction);
        }
        return;
    }
    if (hat != 0)
        return;
    if ((pressed & SDL_HAT_UP) != 0)
        SdlHandleJoystickButtonEvent(
            instanceId, SDL_PORT_JOYSTICK_BUTTON_DPAD_UP, 1, 0);
    else if ((pressed & SDL_HAT_DOWN) != 0)
        SdlHandleJoystickButtonEvent(
            instanceId, SDL_PORT_JOYSTICK_BUTTON_DPAD_DOWN, 1, 0);
    else if ((pressed & SDL_HAT_LEFT) != 0)
        SdlHandleJoystickButtonEvent(
            instanceId, SDL_PORT_JOYSTICK_BUTTON_DPAD_LEFT, 1, 0);
    else if ((pressed & SDL_HAT_RIGHT) != 0)
        SdlHandleJoystickButtonEvent(
            instanceId, SDL_PORT_JOYSTICK_BUTTON_DPAD_RIGHT, 1, 0);
}

BOOL SdlReadJoystickAxisRange(unsigned int deviceIndex,
                                 unsigned int *xMinimum,
                                 unsigned int *xMaximum,
                                 unsigned int *yMinimum,
                                 unsigned int *yMaximum)
{
    if (deviceIndex >= 2)
        return FALSE;
    SdlRefreshJoysticks();
    if (g_aSdlJoystickDevices[deviceIndex].joystick == 0)
        return FALSE;
    *xMinimum = 0;
    *xMaximum = 0xffff;
    *yMinimum = 0;
    *yMaximum = 0xffff;
    return TRUE;
}

void SdlHandleJoystickDeviceEvent(Uint32 type, Sint32 which)
{
    int slot;

    if (type == SDL_JOYDEVICEREMOVED) {
        slot = SdlFindJoystick(which);
        if (slot != -1)
            SdlCloseJoystick(&g_aSdlJoystickDevices[slot]);
    }
    SdlRefreshJoysticks();
    if (SdlSwcFlightActive()) {
        SdlSelectSwcJoystick();
        return;
    }
    if (type == SDL_JOYDEVICEADDED &&
        g_bSdlJoystickInputStarted &&
        nCurrentActiveInputDevice == -1)
        LoadJoystickCalibrationFile(9, 9, SdlGetJoystickDeadZoneSteps(),
                                    SdlGetJoystickDeadZoneSteps());
}

void SdlShutdownJoysticks(void)
{
    int slot;

    slot = 0;
    while (slot < 2) {
        SdlCloseJoystick(&g_aSdlJoystickDevices[slot]);
        slot++;
    }
    g_bSdlJoystickInputStarted = 0;
    g_bSdlJoystickSpaceflightActive = 0;
    g_bSdlTwoAxisModifierActive = 0;
    g_nSdlCommunicationMenuSelection = 0;
    joystickRetryMode = 0;
}
