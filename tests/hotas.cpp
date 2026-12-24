/* Exercise the launcher recorder and the game's flight input without opening a window. */
#include <cstdlib>
#include <cstring>
#include <sstream>
#include "input/hotas.h"
#include "platform/hotas_config.h"
#include "wc1.h"

namespace {

void require(bool ok, const char *description)
{
    if (!ok) {
        fprintf(stderr, "HOTAS check failed: %s\n", description);
        std::exit(EXIT_FAILURE);
    }
}

struct VirtualStick {
    SDL_JoystickID id;
    SDL_Joystick *handle;

    explicit VirtualStick(const char *name)
    {
        SDL_VirtualJoystickDesc desc {};
        desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        desc.type = SDL_JOYSTICK_TYPE_FLIGHT_STICK;
        desc.naxes = 10;
        desc.nbuttons = 48;
        desc.nhats = 3;
        desc.name = name;
        int index = SDL_JoystickAttachVirtualEx(&desc);
        require(index >= 0, "attach virtual stick");
        handle = SDL_JoystickOpen(index);
        require(handle != nullptr, "open virtual stick");
        id = SDL_JoystickInstanceID(handle);
    }

    ~VirtualStick()
    {
        for (int i = 0; i < SDL_NumJoysticks(); ++i) {
            if (SDL_JoystickGetDeviceInstanceID(i) == id) {
                require(SDL_JoystickDetachVirtual(i) == 0, "unplug virtual stick");
                break;
            }
        }
        SDL_JoystickClose(handle);
    }

    void axis(int index, Sint16 value)
    {
        require(SDL_JoystickSetVirtualAxis(handle, index, value) == 0, "set axis");
    }

    void button(int index, bool down)
    {
        require(SDL_JoystickSetVirtualButton(handle, index, down) == 0, "set button");
    }

    void hat(Uint8 value)
    {
        require(SDL_JoystickSetVirtualHat(handle, 2, value) == 0, "set hat");
    }
};

void capture(SdlHotasProfile &profile, int action, SDL_JoystickID device, int kind, int index, int direction)
{
    auto &binding = profile.bindings[action];
    require(SdlCaptureHotasControl(action < SDL_HOTAS_FIRST_KEY, &binding), "record the gesture");
    require(SdlHotasInstance(&binding) == device && binding.kind == kind &&
            binding.index == index && binding.direction == direction, "record the device, control and polarity");
}

void pump()
{
    SDL_Event event;
    SDL_JoystickUpdate();
    while (SDL_PollEvent(&event)) {
        SdlHandleHotasEvent(&event);
        if (event.type == SDL_JOYDEVICEREMOVED || event.type == SDL_JOYDEVICEADDED)
            SdlHandleJoystickDeviceEvent(event.type, event.jdevice.which);
    }
}

void checkFlight()
{
    const char *stickName = "Test \"stick\"";
    const char *leverName = "Test throttle=A\\B";
    const int guns = SdlFindHotasAction("fire-guns");
    const int view = SdlFindHotasAction("front-view");
    const int target = SdlFindHotasAction("next-target");
    const int lock = SdlFindHotasAction("lock-target");
    SdlHotasProfile learned {};
    {
        VirtualStick stick(stickName), throttle(leverName), pedals("Test pedals");
        require(SdlRefreshHotasDevices() >= 3, "discover all three devices");
        throttle.axis(9, 32767);
        stick.button(39, true);
        SdlBeginHotasCapture();
        SdlHotasBinding ignored {};
        require(!SdlCaptureHotasControl(0, &ignored) && !SdlCaptureHotasControl(1, &ignored),
                "ignore resting axes and buttons already held");
        stick.axis(1, -32768);
        capture(learned, SDL_HOTAS_PITCH, stick.id, SDL_HOTAS_AXIS, 1, -1);
        SdlBeginHotasCapture();
        stick.axis(0, 32767);
        capture(learned, SDL_HOTAS_ROLL, stick.id, SDL_HOTAS_AXIS, 0, 1);
        SdlBeginHotasCapture();
        pedals.axis(0, 32767);
        capture(learned, SDL_HOTAS_YAW, pedals.id, SDL_HOTAS_AXIS, 0, 1);
        SdlBeginHotasCapture();
        throttle.axis(9, -32768);
        capture(learned, SDL_HOTAS_THROTTLE, throttle.id, SDL_HOTAS_AXIS, 9, -1);
        SdlBeginHotasCapture();
        stick.button(40, true);
        capture(learned, guns, stick.id, SDL_HOTAS_BUTTON, 40, 0);
        SdlBeginHotasCapture();
        throttle.button(40, true);
        SDL_JoystickUpdate();
        throttle.button(40, false);
        capture(learned, view, throttle.id, SDL_HOTAS_BUTTON, 40, 0);
        SdlBeginHotasCapture();
        stick.hat(SDL_HAT_RIGHT);
        capture(learned, target, stick.id, SDL_HOTAS_HAT, 2, SDL_HAT_RIGHT);
        SdlBeginHotasCapture();
        pedals.axis(3, -30000);
        capture(learned, lock, pedals.id, SDL_HOTAS_AXIS, 3, -1);
    }
    SdlCloseHotasDevices();

    std::stringstream settings;
    settings << "[launcher]\njoystick_mode=6\n";
    SdlWriteHotasConfig(settings, learned);
    settings << "axis-yaw=2 999 -1 0 bad\n[pad]\nfire-guns=\n";
    SdlHotasProfile saved {};
    SdlReadHotasConfig(settings, saved);
    require(!std::memcmp(&saved, &learned, sizeof(saved)), "reload the saved bindings and ignore bad entries");
    require(SdlSetJoystickMode("hotas"), "select HOTAS");
    SdlSetHotasProfile(&saved);
    SdlSetPadBindings("");
    SdlSetJoystickMouseTurning(0);
    SdlSetJoystickDeadZone(11);
    pCurrentEventManagerPump = get_player_input;
    nCurrentActiveInputDevice = 0;
    asShipMaximumSpeedArray[0] = 100;
    VirtualStick throttle(leverName), pedals("Test pedals");
    JOYINFO sample {};
    {
        VirtualStick stick(stickName);
        SdlRefreshHotasDevices();
        require(SdlHotasInstance(&saved.bindings[SDL_HOTAS_PITCH]) == stick.id &&
                SdlHotasInstance(&saved.bindings[SDL_HOTAS_THROTTLE]) == throttle.id,
                "resolve the same devices after they reconnect in another order");
        stick.axis(1, -32768);
        stick.axis(0, 32767);
        pedals.axis(0, 32767);
        throttle.axis(9, -32768);
        pump();
        require(SdlReadJoystick(0, &sample) && sample.wButtons == 0, "start with no buttons held");
        SdlApplyJoystickFlightControls();
        require(stRotationInput.x == 9 && stRotationInput.y == 9 && stRotationInput.z == 9 &&
                anShipSpeed[0] == (100 << 8), "combine the stick, pedals and reversed throttle in flight");
        anShipSpeed[0] = 1234;
        SdlApplyJoystickFlightControls();
        require(anShipSpeed[0] == 1234, "keep a keyboard speed change while the throttle rests");
        throttle.axis(9, 32767);
        throttle.button(40, true);
        pump();
        require(bF1KeyLatch && SdlReadJoystick(0, &sample) && sample.wButtons == 0,
                "the throttle's button selects front view without firing the stick's guns");
        SdlApplyJoystickFlightControls();
        require(anShipSpeed[0] == 0, "idle the reversed throttle");
        stick.button(40, true);
        stick.hat(SDL_HAT_RIGHT);
        pedals.axis(3, -30000);
        pump();
        Uint8 keys[SDL_NUM_SCANCODES] = {};
        const auto *held = SdlPadKeyboardState(keys);
        require(SdlReadJoystick(0, &sample) && sample.wButtons == JOY_BUTTON1 &&
                held[SDL_SCANCODE_T] && held[SDL_SCANCODE_L], "handle the trigger, hat and digital half-axis");
        stick.button(40, false);
        stick.hat(SDL_HAT_CENTERED);
        pedals.axis(3, 0);
        pump();
        SdlApplyJoystickFlightControls();
        SdlApplyJoystickFlightControls();
        require(SdlReadJoystick(0, &sample) && sample.wButtons == 0 &&
                !SdlPadKeyboardState(keys)[SDL_SCANCODE_T], "release the controls");
        stick.button(40, true);
        pump();
    }
    pump();
    SdlApplyJoystickFlightControls();
    require(stRotationInput.x == 0 && stRotationInput.z == 0 && stRotationInput.y == 9 &&
            SdlReadJoystick(0, &sample) && sample.wButtons == 0,
            "unplugging the stick centers its axes and releases its guns while pedals still steer");
    {
        VirtualStick stick(stickName);
        pump();
        stick.axis(1, 32767);
        stick.button(40, true);
        pump();
        SdlApplyJoystickFlightControls();
        require(stRotationInput.x == -9 && SdlReadJoystick(0, &sample) && sample.wButtons == JOY_BUTTON1,
                "reconnecting the stick restores its flight bindings");
    }
    require(SdlSetJoystickMode("original"), "return to the original joystick layout");
    SdlSetPadBindings("");
    SDL_Event event {};
    event.type = SDL_JOYBUTTONDOWN;
    require(!SdlHandleHotasEvent(&event), "the original layout keeps its event handling");
    SdlShutdownJoysticks();
    FlushInputEvents();
}

void checkIdenticalSticks()
{
    VirtualStick first("Test twin");
    SdlHotasBinding left {}, right {};
    {
        VirtualStick second("Test twin");
        SdlRefreshHotasDevices();
        SdlBeginHotasCapture();
        first.button(1, true);
        require(SdlCaptureHotasControl(0, &left), "learn the first identical stick");
        SdlBeginHotasCapture();
        second.button(1, true);
        require(SdlCaptureHotasControl(0, &right), "learn the second identical stick");
        require(left.occurrence != right.occurrence && SdlHotasInstance(&left) == first.id &&
                SdlHotasInstance(&right) == second.id, "distinguish two connected sticks of one model");
    }
    SdlRefreshHotasDevices();
    require(SdlHotasInstance(&left) == first.id && SdlHotasInstance(&right) < 0,
            "an unplugged twin does not take over the other's controls");
    SdlCloseHotasDevices();
}

}

int main()
{
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    require(SDL_Init(SDL_INIT_JOYSTICK | SDL_INIT_EVENTS) == 0, "initialize SDL joysticks");
    checkFlight();
    checkIdenticalSticks();
    SDL_Quit();
    puts("HOTAS recorder, settings, flight controls and reconnect: OK");
}
