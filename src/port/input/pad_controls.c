/* The Custom joystick mode in play: the bindings of pad_bindings.h, read from
 * [pad] lines over the defaults, and the buttons, hats and axes that fly with
 * them. joystick.c reads the devices. */
#include "wc1.h"

#include "joystick_internal.h"
#include "hotas.h"
#include "keymap_actions.h"
#include "pad_bindings.h"

/* The Custom mode's bindings: a flight key's action, a special function or
 * an axis function for each control of pad_bindings.h. */
typedef enum SdlPadFunctionKind {
    SDL_PAD_UNBOUND,
    SDL_PAD_KEY,
    SDL_PAD_CYCLE_VIEWS,
    SDL_PAD_ROLL_AND_SPEED,
    SDL_PAD_AXIS
} SdlPadFunctionKind;

/* g_apszSdlPadAxisFunctions' order. */
typedef enum SdlPadAxisFunction {
    SDL_PAD_PITCH,
    SDL_PAD_YAW,
    SDL_PAD_ROLL,
    SDL_PAD_SPEED,
    SDL_PAD_THROTTLE
} SdlPadAxisFunction;

typedef struct SdlPadBinding {
    SdlPadFunctionKind kind;
    /* The action's index in g_aSdlPadActions, or the SdlPadAxisFunction. */
    int value;
    /* 1, or -1 for a reversed axis. */
    int sign;
} SdlPadBinding;

/* The flight keys' actions (keymap_actions.h), with the key and modifier
 * that the game's own handler reads. */
typedef struct SdlPadAction {
    const char *id;
    SDL_Scancode key;
    Uint16 modifier;
} SdlPadAction;

#define SDL_PAD_ACTION(id, key, modifier, ...) {id, key, modifier},
static const SdlPadAction g_aSdlPadActions[] = {
    SDL_KEYMAP_ACTION_LIST(SDL_PAD_ACTION)
};
#undef SDL_PAD_ACTION

#define SDL_PAD_ACTIONS \
    ((int)(sizeof(g_aSdlPadActions) / sizeof(g_aSdlPadActions[0])))

/* A button held on a speed key repeats it, as a held key repeats, with the
 * delay and rate of the mouse buttons' keys (src/port/input/events.c). */
#define SDL_PAD_KEY_DELAY 250
#define SDL_PAD_KEY_REPEAT 33

/* HOTAS indexes bindings by action and the other layouts index by control. */
#define SDL_PAD_CAPACITY (SDL_PAD_ACTIONS > SDL_PAD_CONTROLS ? SDL_PAD_ACTIONS : SDL_PAD_CONTROLS)
static SdlHotasProfile hotasProfile;
static SDL_JoystickID hotasPressedBy[SDL_PAD_ACTIONS];
static int lastHotasThrottle = -1;
static SdlPadBinding g_aSdlPadBindings[SDL_PAD_CAPACITY];
/* The guns fire and the afterburner burns while their buttons are held, as
 * the joystick's first button and the WCAT layouts' X do. */
static int g_nSdlPadFireGuns = -1;
static int g_nSdlPadAfterburner = -1;
/* Frames for which a pressed button's key stays held even if it was let go
 * at once, so that the game reads the key's modifier with the press. */
static Uint8 g_abSdlPadLatches[SDL_PAD_CAPACITY];
static Uint32 g_adwSdlPadRepeats[SDL_PAD_CAPACITY];
/* The left stick's steps, which the bindings take over from the game. */
static int g_nSdlPadStickX;
static int g_nSdlPadStickY;
/* The pitch, yaw and roll that the axes gave in the last frame. */
static int g_anSdlPadTurns[3];

static int SdlHotasMode(void)
{
    return SdlJoystickModeSetting() == SDL_PORT_JOYSTICK_HOTAS;
}

static int SdlPadBindingCount(void)
{
    return SdlHotasMode() ? SDL_PAD_ACTIONS : SDL_PAD_CONTROLS;
}

void SdlSetHotasProfile(const SdlHotasProfile *profile)
{
    hotasProfile = *profile;
    SdlEndPadFlight();
}

static int SdlPadNameIs(const char *name, size_t length, const char *expected)
{
    return strlen(expected) == length && memcmp(name, expected, length) == 0;
}

static int SdlFindPadAction(const char *name, size_t length)
{
    int action;

    for (action = 0; action < SDL_PAD_ACTIONS; action++) {
        if (SdlPadNameIs(name, length, g_aSdlPadActions[action].id))
            return action;
    }
    return -1;
}

/* Reads one function for a control; 0 when the control cannot take it. */
static int SdlParsePadFunction(int control, const char *name, size_t length,
                               SdlPadBinding *binding)
{
    int index;

    binding->kind = SDL_PAD_UNBOUND;
    binding->value = 0;
    binding->sign = 1;
    if (length == 0)
        return 1;
    if (SdlPadControlTakesAxis(control)) {
        const char *axis = name;
        size_t axisLength = length;
        int sign = 1;

        if (*axis == '-') {
            sign = -1;
            axis++;
            axisLength--;
        }
        for (index = 0; index < SDL_PAD_AXIS_FUNCTIONS; index++) {
            if (SdlPadNameIs(axis, axisLength, g_apszSdlPadAxisFunctions[index])) {
                binding->kind = SDL_PAD_AXIS;
                binding->value = index;
                binding->sign = sign;
                return 1;
            }
        }
    }
    if (!SdlPadControlTakesButton(control))
        return 0;
    if (SdlPadNameIs(name, length, "cycle-views")) {
        binding->kind = SDL_PAD_CYCLE_VIEWS;
        return 1;
    }
    if (SdlPadNameIs(name, length, "roll-and-speed")) {
        binding->kind = SDL_PAD_ROLL_AND_SPEED;
        return 1;
    }
    index = SdlFindPadAction(name, length);
    if (index < 0)
        return 0;
    binding->kind = SDL_PAD_KEY;
    binding->value = index;
    return 1;
}

/* The Custom mode's "control=function" lines over its defaults for the axis
 * layout, so the axis layout must be set first. */
void SdlSetPadBindings(const char *text)
{
    const char *line = SdlHotasMode() || SdlPadPreset() != SDL_PAD_SOURCE_AUTO ? NULL : text;
    int source = SdlPadSource();
    int presetSource = source == SDL_PAD_SOURCE_STEAM_DECK ||
        source == SDL_PAD_SOURCE_STEAM_CONTROLLER;
    int control;

    for (control = 0; control < SdlPadBindingCount(); control++) {
        if (SdlHotasMode()) {
            g_aSdlPadBindings[control].kind = hotasProfile.bindings[SDL_HOTAS_FIRST_KEY + control].kind
                ? SDL_PAD_KEY : SDL_PAD_UNBOUND;
            g_aSdlPadBindings[control].value = control;
            continue;
        }
        const char *name = (SdlPadPreset() != SDL_PAD_SOURCE_AUTO ||
            (SdlJoystickModeSetting() == SDL_PORT_JOYSTICK_CUSTOM && presetSource &&
             control < SDL_PAD_GAMEPAD_CONTROLS))
            ? SdlPresetPadFunction(source, control)
            : SdlDefaultPadFunction(control, SdlJoystickAxesSetting());

        SdlParsePadFunction(control, name, strlen(name), &g_aSdlPadBindings[control]);
    }
    while (line != NULL && *line != '\0') {
        const char *end = strchr(line, '\n');
        size_t length = end != NULL ? (size_t)(end - line) : strlen(line);
        const char *separator = memchr(line, '=', length);

        if (separator != NULL) {
            size_t nameLength = (size_t)(separator - line);
            size_t valueLength = length - nameLength - 1;
            SdlPadBinding binding;

            for (control = 0; control < SDL_PAD_CONTROLS; control++) {
                if (SdlPadNameIs(line, nameLength, g_apszSdlPadControls[control]))
                    break;
            }
            if (control < SDL_PAD_CONTROLS &&
                SdlParsePadFunction(control, separator + 1, valueLength, &binding))
                g_aSdlPadBindings[control] = binding;
            else
                fprintf(stderr, "Ignoring the game controller binding \"%.*s\".\n",
                        (int)length, line);
        }
        line = end != NULL ? end + 1 : NULL;
    }
    g_nSdlPadFireGuns = SdlFindPadAction("fire-guns", strlen("fire-guns"));
    g_nSdlPadAfterburner = SdlFindPadAction("afterburner", strlen("afterburner"));
}

/* The Custom mode's controls a device takes (pad_bindings.h): a mapped
 * controller the gamepad's, any other joystick its own buttons, hats and
 * axes. */
int SdlPadDeviceControl(const SdlJoystickDevice *device, int control)
{
    if (SdlPadPreset() == SDL_PAD_SOURCE_AUTO && device->controller == 0 &&
        (SdlPadChosenSource() == SDL_PAD_SOURCE_GAMEPAD ||
         SdlPadChosenSource() == SDL_PAD_SOURCE_STEAM_DECK ||
         SdlPadChosenSource() == SDL_PAD_SOURCE_STEAM_CONTROLLER))
        return 0;
    return device->controller != 0 ? control < SDL_PAD_GAMEPAD_CONTROLS
                                    : control >= SDL_PAD_GAMEPAD_CONTROLS;
}

/* Whether one of the Custom mode's buttons is held: a mapped controller's
 * button or trigger, or another joystick's button or hat direction. */
static int SdlPadControlHeld(SdlJoystickDevice *device, int control)
{
    if (SdlHotasMode())
        return SdlHotasButtonHeld(&hotasProfile.bindings[SDL_HOTAS_FIRST_KEY + control]);
    if (!SdlPadDeviceControl(device, control))
        return 0;
    if (device->controller != NULL &&
        (control == SDL_PAD_LEFT_TRIGGER || control == SDL_PAD_RIGHT_TRIGGER))
        return SdlReadJoystickTrigger(device, control == SDL_PAD_RIGHT_TRIGGER ? 0 : 1);
    return SdlJoystickControlHeld(device, control, SdlPadSource());
}

/* Whether a button bound to a function (for a key, the action) is held. */
static int SdlPadFunctionHeld(SdlJoystickDevice *device, SdlPadFunctionKind kind,
                              int action)
{
    int control;

    for (control = 0; control < SdlPadBindingCount(); control++) {
        if (g_aSdlPadBindings[control].kind == kind &&
            (kind != SDL_PAD_KEY || g_aSdlPadBindings[control].value == action) &&
            SdlPadControlHeld(device, control))
            return 1;
    }
    return 0;
}

/* WC1's flight in the Custom mode. */
int SdlPadBindingsActive(void)
{
    return (SdlJoystickModeSetting() == SDL_PORT_JOYSTICK_CUSTOM || SdlHotasMode()) &&
        pCurrentEventManagerPump == get_player_input && !SdlSwcFlightActive();
}

/* In the Custom mode, take the left stick's steps through j.cal and centre
 * the game's stick; SdlApplyJoystickFlightControls applies the bindings. */
void SdlTakeFlightStickSample(void)
{
    int slot = nCurrentActiveInputDevice;

    if (!SdlPadBindingsActive() || slot < 0 || slot >= 2)
        return;
    g_nSdlPadStickX = aInputDevSamples[slot].x;
    g_nSdlPadStickY = aInputDevSamples[slot].y;
    aInputDevSamples[slot].x = 0;
    aInputDevSamples[slot].y = 0;
}

/* A Custom-mode axis: its step, -9 to 9 (0 to 9 for a trigger), and its
 * position, 0 to 65535. 0 when the device has no such axis. */
static int SdlReadPadAxis(const SdlJoystickDevice *device, int control,
                          int stickX, int stickY,
                          const Sint16 *extra, int extraCount,
                          int *step, int *position)
{
    Sint16 raw;
    int axis;

    if (!SdlPadDeviceControl(device, control))
        return 0;
    /* Another joystick's axes by number, in pairs read as a stick's; its
       first two are the stick the game calibrates. */
    if (control >= SDL_PAD_STICK_AXIS) {
        axis = control - SDL_PAD_STICK_AXIS;
        if (axis >= SDL_JoystickNumAxes(device->joystick))
            return 0;
        raw = SdlReadJoystickAxis(device, axis);
        *step = axis == 0 ? stickX : axis == 1 ? stickY : SdlNormalizeFlightAxis(raw);
        *position = raw + 32768;
        if ((axis & 1) != 0) {
            *step = -*step;
            *position = 65535 - *position;
        }
        return 1;
    }
    switch (control) {
    case SDL_PAD_LEFT_STICK_X:
        *step = stickX;
        *position = SdlReadJoystickAxis(device, 0) + 32768;
        return 1;
    case SDL_PAD_LEFT_STICK_Y:
        *step = -stickY;
        *position = 32767 - SdlReadJoystickAxis(device, 1);
        return 1;
    case SDL_PAD_RIGHT_STICK_X:
        if (extraCount < 1)
            return 0;
        *step = SdlNormalizeFlightAxis(extra[0]);
        *position = extra[0] + 32768;
        return 1;
    case SDL_PAD_RIGHT_STICK_Y:
        if (extraCount < 2)
            return 0;
        *step = -SdlNormalizeFlightAxis(extra[1]);
        *position = 32767 - extra[1];
        return 1;
    case SDL_PAD_LEFT_TRIGGER:
    case SDL_PAD_RIGHT_TRIGGER:
        if (device->controller == 0)
            return 0;
        raw = SDL_GameControllerGetAxis(device->controller,
            control == SDL_PAD_RIGHT_TRIGGER ? SDL_CONTROLLER_AXIS_TRIGGERRIGHT
                                             : SDL_CONTROLLER_AXIS_TRIGGERLEFT);
        *step = SdlNormalizeFlightAxis(raw);
        *position = raw > 0 ? raw * 2 : 0;
        return 1;
    default:
        return 0;
    }
}

/* The Custom mode's axes, summed per function; roll-and-speed turns yaw
 * into roll and pitch into speed. throttle stays -1 without a throttle. */
static void SdlAddPadAxes(SdlJoystickDevice *device, int stickX, int stickY,
                          int turns[3], int *speed, int *throttle)
{
    Sint16 extra[2] = {0, 0};
    int extraCount;
    int modifier;
    int control;

    if (SdlHotasMode()) {
        Sint16 value;

        for (control = SDL_HOTAS_PITCH; control <= SDL_HOTAS_ROLL; control++) {
            if (SdlReadHotasAxis(&hotasProfile.bindings[control], &value))
                turns[control] = SdlNormalizeFlightAxis(value);
        }
        if (SdlReadHotasAxis(&hotasProfile.bindings[SDL_HOTAS_THROTTLE], &value))
            *throttle = value + 32768;
        return;
    }
    modifier = SdlPadFunctionHeld(device, SDL_PAD_ROLL_AND_SPEED, 0);
    extraCount = SdlReadExtraJoystickAxes(&extra[0], &extra[1]);
    for (control = 0; control < SDL_PAD_CONTROLS; control++) {
        const SdlPadBinding *binding = &g_aSdlPadBindings[control];
        int function = binding->value;
        int step;
        int position;

        if (binding->kind != SDL_PAD_AXIS ||
            !SdlReadPadAxis(device, control, stickX, stickY, extra, extraCount,
                            &step, &position))
            continue;
        if (modifier && function == SDL_PAD_YAW)
            function = SDL_PAD_ROLL;
        else if (modifier && function == SDL_PAD_PITCH)
            function = SDL_PAD_SPEED;
        if (function == SDL_PAD_THROTTLE) {
            if (*throttle < 0)
                *throttle = binding->sign < 0 ? 65535 - position : position;
        } else if (function == SDL_PAD_SPEED) {
            *speed += binding->sign * step;
        } else {
            turns[function] += binding->sign * step;
        }
    }
}

/* One flight frame in the Custom mode. An axis steers only while off
 * centre, so the keys and the mouse work while the sticks rest. */
void SdlApplyPadFlightControls(SdlJoystickDevice *device)
{
    int turns[3] = {0, 0, 0};
    int speed = 0;
    int throttle = -1;
    int control;
    int axis;
    Uint32 now;

    if (SdlPadFunctionHeld(device, SDL_PAD_KEY, g_nSdlPadAfterburner))
        your_afterburner();
    SdlAddPadAxes(device, g_nSdlPadStickX, g_nSdlPadStickY, turns, &speed, &throttle);
    for (axis = 0; axis < 3; axis++) {
        int turn = SdlClampTurn(turns[axis]);

        if (axis != SDL_PAD_ROLL)
            turn = SdlScaleJoystickTurn((short)turn);
        if (turn != 0 || g_anSdlPadTurns[axis] != 0) {
            if (axis == SDL_PAD_PITCH)
                stRotationInput.x = turn;
            else if (axis == SDL_PAD_YAW)
                stRotationInput.y = turn;
            else
                stRotationInput.z = turn;
        }
        g_anSdlPadTurns[axis] = turn;
    }
    speed = SdlClampTurn(speed);
    if (speed != 0)
        accelerate(speed / 2);
    if (throttle < 0) {
        lastHotasThrottle = -1;
    } else if (!SdlHotasMode() || lastHotasThrottle < 0 ||
               abs(throttle - lastHotasThrottle) >= 256 ||
               (throttle != lastHotasThrottle && (throttle == 0 || throttle == 65535))) {
        /* Let speed keys work while the physical lever rests. */
        SdlApplyThrottlePosition((unsigned int)throttle);
        lastHotasThrottle = throttle;
    }

    now = SDL_GetTicks();
    for (control = 0; control < SdlPadBindingCount(); control++) {
        const SdlPadBinding *binding = &g_aSdlPadBindings[control];

        if (binding->kind == SDL_PAD_KEY &&
            (g_aSdlPadActions[binding->value].key == SDL_SCANCODE_EQUALS ||
             g_aSdlPadActions[binding->value].key == SDL_SCANCODE_MINUS) &&
            SdlPadControlHeld(device, control) &&
            SDL_TICKS_PASSED(now, g_adwSdlPadRepeats[control])) {
            g_adwSdlPadRepeats[control] = now + SDL_PAD_KEY_REPEAT;
            SdlQueueScanCodePress((unsigned short)SdlTranslateScanCode(
                g_aSdlPadActions[binding->value].key));
        }
        if (g_abSdlPadLatches[control] != 0)
            g_abSdlPadLatches[control]--;
    }
    g_nSdlPadStickX = 0;
    g_nSdlPadStickY = 0;
}

/* The gamepad's D-pad, or another joystick's first hat. */
static int SdlPadControlIsDpad(int control)
{
    return (control >= SDL_PAD_DPAD_UP && control < SDL_PAD_BUTTONS) ||
        (control >= SDL_PAD_STICK_HAT && control < SDL_PAD_STICK_HAT + 4);
}

/* The keys that the Custom mode's held buttons hold in flight, for the
 * game's GetAsyncKeyState: steering, the full turn rate and a key's
 * modifier. The D-pad leaves the communications display's choices alone. */
const Uint8 *SdlPadKeyboardState(const Uint8 *keys)
{
    static Uint8 heldKeys[SDL_NUM_SCANCODES];
    SdlJoystickDevice *device;
    int copied = 0;
    int control;
    int slot = nCurrentActiveInputDevice;

    if (!SdlSpaceflightInputActive())
        return keys;
    device = NULL;
    if (!SdlHotasMode()) {
        if (SdlJoystickModeSetting() != SDL_PORT_JOYSTICK_CUSTOM ||
            slot < 0 || slot >= 2 || SdlJoystickInSlot(slot)->joystick == NULL)
            return keys;
        device = SdlJoystickInSlot(slot);
    }
    for (control = 0; control < SdlPadBindingCount(); control++) {
        const SdlPadBinding *binding = &g_aSdlPadBindings[control];
        const SdlPadAction *action;

        if (binding->kind != SDL_PAD_KEY || binding->value == g_nSdlPadFireGuns ||
            binding->value == g_nSdlPadAfterburner ||
            (!SdlHotasMode() && SdlPadControlIsDpad(control) && get_mode(1) == 4) ||
            (g_abSdlPadLatches[control] == 0 && !SdlPadControlHeld(device, control)))
            continue;
        if (!copied) {
            memcpy(heldKeys, keys, sizeof(heldKeys));
            copied = 1;
        }
        action = &g_aSdlPadActions[binding->value];
        heldKeys[action->key] = 1;
        if ((action->modifier & KMOD_CTRL) != 0)
            heldKeys[SDL_SCANCODE_LCTRL] = 1;
    }
    return copied ? heldKeys : keys;
}

/* A Custom button presses its action's key once; the guns, afterburner and
 * roll-and-speed act while it is held instead. */
void SdlPressPadControl(int button)
{
    const SdlPadBinding *binding;
    int scanCode;

    if (!SdlHotasMode() && !SdlPadControlTakesButton(button))
        return;
    binding = &g_aSdlPadBindings[button];
    if (binding->kind == SDL_PAD_CYCLE_VIEWS) {
        SdlCycleFlightView();
        return;
    }
    if (binding->kind != SDL_PAD_KEY || binding->value == g_nSdlPadFireGuns ||
        binding->value == g_nSdlPadAfterburner)
        return;
    scanCode = SdlTranslateScanCode(g_aSdlPadActions[binding->value].key);
    if (scanCode == SCAN_NONE)
        return;
    /* F1's handler acts only on a fresh press, which the window marks with
       this latch (SdlQueueGameKey, as the original's window procedure);
       without it a button bound to the front view did nothing. */
    if (scanCode == SCAN_F1)
        bF1KeyLatch = 1;
    g_abSdlPadLatches[button] = 2;
    g_adwSdlPadRepeats[button] = SDL_GetTicks() + SDL_PAD_KEY_DELAY;
    if (SdlJoystickDebugging()) {
        printf("SDL joystick button %d -> %s, scan 0x%02x\n", button,
               g_aSdlPadActions[binding->value].id, (unsigned int)scanCode);
        fflush(stdout);
    }
    SdlQueueScanCodePress((unsigned short)scanCode);
}

/* Raw SDL events preserve a quick tap between two flight samples. */
int SdlHandleHotasEvent(const SDL_Event *event)
{
    SDL_JoystickID which;
    int kind, index, value, control;

    if (!SdlHotasMode())
        return 0;
    if (event->type == SDL_JOYDEVICEREMOVED) {
        for (control = 0; control < SDL_PAD_ACTIONS; control++) {
            if (hotasPressedBy[control] == event->jdevice.which) {
                hotasPressedBy[control] = -1;
                g_abSdlPadLatches[control] = 0;
            }
        }
        return 0;
    }
    if (!SdlSpaceflightInputActive() || nArcadeState != 0)
        return 0;
    switch (event->type) {
    case SDL_JOYBUTTONDOWN:
    case SDL_JOYBUTTONUP:
        which = event->jbutton.which;
        kind = SDL_HOTAS_BUTTON;
        index = event->jbutton.button;
        value = event->type == SDL_JOYBUTTONDOWN;
        break;
    case SDL_JOYHATMOTION:
        which = event->jhat.which;
        kind = SDL_HOTAS_HAT;
        index = event->jhat.hat;
        value = event->jhat.value;
        break;
    case SDL_JOYAXISMOTION:
        which = event->jaxis.which;
        kind = SDL_HOTAS_AXIS;
        index = event->jaxis.axis;
        value = event->jaxis.value;
        break;
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_CONTROLLERBUTTONUP:
    case SDL_CONTROLLERAXISMOTION:
        return 1;
    default:
        return 0;
    }
    for (control = 0; control < SDL_PAD_ACTIONS; control++) {
        const SdlHotasBinding *binding = &hotasProfile.bindings[SDL_HOTAS_FIRST_KEY + control];
        int down;

        if (binding->kind != kind || binding->index != index || SdlHotasInstance(binding) != which)
            continue;
        if (kind == SDL_HOTAS_AXIS)
            down = binding->direction * value >= (hotasPressedBy[control] == which ? 8192 : 16384);
        else if (kind == SDL_HOTAS_HAT)
            down = (value & binding->direction) != 0;
        else
            down = value;
        if (down && hotasPressedBy[control] != which) {
            if (control == g_nSdlPadFireGuns)
                g_abSdlPadLatches[control] = 1;
            else
                SdlPressPadControl(control);
        }
        hotasPressedBy[control] = down ? which : -1;
    }
    return 1;
}


int SdlPadFiresGuns(SdlJoystickDevice *device)
{
    if (SdlHotasMode() && g_nSdlPadFireGuns >= 0 && g_abSdlPadLatches[g_nSdlPadFireGuns])
        return SdlHotasInstance(&hotasProfile.bindings[SDL_HOTAS_FIRST_KEY + g_nSdlPadFireGuns]) >= 0;
    return SdlPadFunctionHeld(device, SDL_PAD_KEY, g_nSdlPadFireGuns);
}

/* An axis steers while off centre and once more as it returns. */
int SdlLivePadSteering(SdlJoystickDevice *device, int x, int y, short *pitch, short *yaw)
{
    int turns[3] = {0, 0, 0};
    int speed = 0;
    int throttle = -1;
    int steered = 0;
    int turn;

    SdlAddPadAxes(device, x, y, turns, &speed, &throttle);
    turn = SdlScaleJoystickTurn((short)SdlClampTurn(turns[SDL_PAD_PITCH]));
    if (turn != 0 || g_anSdlPadTurns[SDL_PAD_PITCH] != 0) {
        *pitch = (short)turn;
        steered = 1;
    }
    turn = SdlScaleJoystickTurn((short)SdlClampTurn(turns[SDL_PAD_YAW]));
    if (turn != 0 || g_anSdlPadTurns[SDL_PAD_YAW] != 0) {
        *yaw = (short)turn;
        steered = 1;
    }
    return steered;
}

void SdlEndPadFlight(void)
{
    memset(g_abSdlPadLatches, 0, sizeof(g_abSdlPadLatches));
    memset(g_anSdlPadTurns, 0, sizeof(g_anSdlPadTurns));
    memset(hotasPressedBy, -1, sizeof(hotasPressedBy));
    lastHotasThrottle = -1;
    g_nSdlPadStickX = 0;
    g_nSdlPadStickY = 0;
}
