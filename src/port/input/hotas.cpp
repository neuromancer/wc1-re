/* Read separate SDL sticks, throttles and pedals as one flight setup. */
#include "hotas.h"
#include "sdl2-re/devices.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

struct Device {
    SdlHotasBinding identity {};
    int occurrence = 0;
    std::vector<Sint16> axes;
    std::vector<Uint8> buttons, hats;
};

std::vector<SdlJoystickDevice> sticks;
std::vector<Device> devices;
bool started;

const char *const actionIds[] = {
    "axis-pitch", "axis-yaw", "axis-roll", "axis-throttle",
#define SDL_HOTAS_KEY(id, ...) id,
    SDL_KEYMAP_ACTION_LIST(SDL_HOTAS_KEY)
#undef SDL_HOTAS_KEY
};
static_assert(SDL_arraysize(actionIds) == SDL_HOTAS_ACTIONS, "HOTAS action count");

template<size_t N> void copyName(char (&out)[N], const char *in)
{
    SDL_utf8strlcpy(out, in ? in : "", N);
    for (char *p = out; *p; ++p) {
        if (*p == '\r' || *p == '\n' || *p == '\t')
            *p = ' ';
    }
}

bool sameModel(const SdlHotasBinding &a, const SdlHotasBinding &b)
{
    return std::strcmp(a.guid, b.guid) == 0 && std::strcmp(a.name, b.name) == 0;
}

void snapshot(int slot)
{
    auto &device = devices[slot];
    SDL_Joystick *stick = sticks[slot].joystick;
    device.axes.resize(std::max(0, SDL_JoystickNumAxes(stick)));
    device.buttons.resize(std::max(0, SDL_JoystickNumButtons(stick)));
    device.hats.resize(std::max(0, SDL_JoystickNumHats(stick)));
    for (size_t i = 0; i < device.axes.size(); ++i)
        device.axes[i] = SDL_JoystickGetAxis(stick, i);
    for (size_t i = 0; i < device.buttons.size(); ++i)
        device.buttons[i] = SDL_JoystickGetButton(stick, i);
    for (size_t i = 0; i < device.hats.size(); ++i)
        device.hats[i] = SDL_JoystickGetHat(stick, i);
}

void deviceChanged(void *, int slot, int index)
{
    auto &device = devices[slot];
    device = Device{};
    if (index < 0)
        return;
    SDL_Joystick *stick = sticks[slot].joystick;
    auto &id = device.identity;
    SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(stick), id.guid, sizeof(id.guid));
    copyName(id.name, SDL_JoystickName(stick));
#if SDL_VERSION_ATLEAST(2, 0, 14)
    copyName(id.serial, SDL_JoystickGetSerial(stick));
#endif
#if SDL_VERSION_ATLEAST(2, 24, 0)
    copyName(id.path, SDL_JoystickPath(stick));
#endif
    int ordinal = 1;
    while (std::any_of(devices.begin(), devices.end(), [&](const Device &other) {
        return other.occurrence == ordinal && sameModel(id, other.identity);
    }))
        ++ordinal;
    device.occurrence = ordinal;
    snapshot(slot);
}

SdlJoystickSlots slots {nullptr, 0, deviceChanged, nullptr, 1};

int findDevice(const SdlHotasBinding &binding)
{
    int matches = 0, candidate = -1, ordinal = -1;
    if (binding.kind == SDL_HOTAS_NONE)
        return -1;
    for (int i = 0; i < slots.count; ++i) {
        const auto &id = devices[i].identity;
        if (!sticks[i].joystick || !sameModel(binding, id) ||
            (binding.serial[0] && std::strcmp(binding.serial, id.serial) != 0))
            continue;
        if (binding.path[0] && std::strcmp(binding.path, id.path) == 0)
            return i;
        if (binding.occurrence == devices[i].occurrence)
            ordinal = i;
        ++matches;
        candidate = i;
    }
    if (matches == 1 && (binding.serial[0] || !binding.occurrence))
        return candidate;
    return binding.path[0] ? -1 : ordinal;
}

SdlHotasBinding control(int slot, int kind, int index, int direction)
{
    auto result = devices[slot].identity;
    if (std::count_if(devices.begin(), devices.end(), [&](const Device &d) {
        return d.occurrence && sameModel(result, d.identity);
    }) > 1)
        result.occurrence = devices[slot].occurrence;
    result.kind = kind;
    result.index = index;
    result.direction = direction;
    return result;
}

bool captureDigital(int slot, int kind, size_t index, Uint8 value, SdlHotasBinding *binding)
{
    auto &states = kind == SDL_HOTAS_BUTTON ? devices[slot].buttons : devices[slot].hats;
    if (index >= states.size())
        return false;
    Uint8 pressed = value & ~states[index];
    states[index] = value;
    if (!pressed || (value & (value - 1)) != 0)
        return false;
    *binding = control(slot, kind, index, kind == SDL_HOTAS_HAT ? value : 0);
    return true;
}

/* A momentary switch can press and release between two launcher ticks. */
bool captureDigitalEvents(SdlHotasBinding *binding)
{
    SDL_Event event;
    while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_JOYHATMOTION, SDL_JOYBUTTONUP) > 0) {
        bool hat = event.type == SDL_JOYHATMOTION;
        int slot = SdlFindJoystickSlot(&slots, hat ? event.jhat.which : event.jbutton.which);
        if (slot >= 0 && captureDigital(slot, hat ? SDL_HOTAS_HAT : SDL_HOTAS_BUTTON,
                                       hat ? event.jhat.hat : event.jbutton.button,
                                       hat ? event.jhat.value : event.jbutton.state, binding))
            return true;
    }
    return false;
}

} // namespace

const char *SdlHotasActionId(int action)
{
    return action >= 0 && action < SDL_HOTAS_ACTIONS ? actionIds[action] : "";
}

int SdlFindHotasAction(const char *id)
{
    for (int i = 0; i < SDL_HOTAS_ACTIONS; ++i) {
        if (std::strcmp(actionIds[i], id) == 0)
            return i;
    }
    return -1;
}

int SdlRefreshHotasDevices(void)
{
    if (!started) {
        SDL_SetMainReady();
        if (SDL_InitSubSystem(SDL_INIT_JOYSTICK) < 0)
            return 0;
        started = true;
    }
    SDL_LockJoysticks();
    int count = SDL_NumJoysticks();
    if (count > slots.count) {
        sticks.resize(count);
        devices.resize(count);
        slots.devices = sticks.data();
        slots.count = count;
    }
    SdlRefreshJoystickSlots(&slots, nullptr, slots.count);
    SDL_UnlockJoysticks();
    return static_cast<int>(std::count_if(sticks.begin(), sticks.end(),
        [](const SdlJoystickDevice &s) { return s.joystick != nullptr; }));
}

void SdlCloseHotasDevices(void)
{
    if (!started)
        return;
    for (int i = 0; i < slots.count; ++i)
        SdlCloseJoystickSlot(&slots, i);
    slots.devices = nullptr;
    slots.count = 0;
    devices.clear();
    sticks.clear();
    SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
    started = false;
}

SDL_JoystickID SdlHotasInstance(const SdlHotasBinding *binding)
{
    int slot = findDevice(*binding);
    return slot < 0 ? -1 : sticks[slot].instanceId;
}

int SdlReadHotasAxis(const SdlHotasBinding *binding, Sint16 *value)
{
    int slot = findDevice(*binding);
    if (slot < 0 || binding->kind != SDL_HOTAS_AXIS || binding->index < 0 ||
        binding->index >= SDL_JoystickNumAxes(sticks[slot].joystick))
        return 0;
    Sint16 raw = SDL_JoystickGetAxis(sticks[slot].joystick, binding->index);
    *value = binding->direction < 0 ? -1 - raw : raw;
    return 1;
}

int SdlHotasButtonHeld(const SdlHotasBinding *binding)
{
    int slot = findDevice(*binding);
    if (slot < 0 || binding->index < 0)
        return 0;
    auto *stick = sticks[slot].joystick;
    if (binding->kind == SDL_HOTAS_BUTTON && binding->index < SDL_JoystickNumButtons(stick))
        return SDL_JoystickGetButton(stick, binding->index);
    if (binding->kind == SDL_HOTAS_HAT && binding->index < SDL_JoystickNumHats(stick))
        return SDL_JoystickGetHat(stick, binding->index) & binding->direction;
    return binding->kind == SDL_HOTAS_AXIS && binding->index < SDL_JoystickNumAxes(stick) &&
        binding->direction * SDL_JoystickGetAxis(stick, binding->index) >= 16384;
}

void SdlBeginHotasCapture(void)
{
    SDL_JoystickUpdate();
    SDL_FlushEvents(SDL_JOYHATMOTION, SDL_JOYBUTTONUP);
    for (int i = 0; i < slots.count; ++i) {
        if (sticks[i].joystick)
            snapshot(i);
    }
}

int SdlCaptureHotasControl(int analog, SdlHotasBinding *binding)
{
    int largest = analog ? 10000 : 20000;
    int axisSlot = -1, axis = 0, sign = 1;
    SDL_JoystickUpdate();
    if (!analog && captureDigitalEvents(binding))
        return 1;
    for (int slot = 0; slot < slots.count; ++slot) {
        auto *stick = sticks[slot].joystick;
        if (!stick)
            continue;
        auto &device = devices[slot];
        if (!analog) {
            for (size_t i = 0; i < device.buttons.size(); ++i) {
                if (captureDigital(slot, SDL_HOTAS_BUTTON, i, SDL_JoystickGetButton(stick, i), binding))
                    return 1;
            }
            for (size_t i = 0; i < device.hats.size(); ++i) {
                if (captureDigital(slot, SDL_HOTAS_HAT, i, SDL_JoystickGetHat(stick, i), binding))
                    return 1;
            }
        }
        for (size_t i = 0; i < device.axes.size(); ++i) {
            int raw = SDL_JoystickGetAxis(stick, i);
            int delta = raw - device.axes[i];
            if (std::abs(delta) > largest && (analog || (delta > 0 ? raw : -raw) >= 16384)) {
                largest = std::abs(delta);
                axisSlot = slot;
                axis = i;
                sign = delta > 0 ? 1 : -1;
            }
        }
    }
    if (axisSlot < 0)
        return 0;
    *binding = control(axisSlot, SDL_HOTAS_AXIS, axis, sign);
    return 1;
}
