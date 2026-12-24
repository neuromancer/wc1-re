#include "launcher_hotas.h"

#include <array>
#include <chrono>
#include <vector>

namespace wc1_launcher {

HotasSession::HotasSession(const slint::ComponentHandle<LauncherWindow> &launcher, SdlHotasProfile &bindings)
    : window(launcher), profile(bindings)
{
    window->on_hotas_live_changed([this](bool live) {
        if (live)
            show();
        else
            hide();
    });
    window->on_hotas_assign([this](int action) {
        if (action < 0 || action >= SDL_HOTAS_ACTIONS)
            return;
        SdlBeginHotasCapture();
        window->set_hotas_learning(action);
    });
    window->on_hotas_cancel([this]() { window->set_hotas_learning(-1); });
    window->on_hotas_clear([this](int action) {
        if (action >= 0 && action < SDL_HOTAS_ACTIONS) {
            profile.bindings[action] = {};
            publish();
        }
    });
}

void HotasSession::show()
{
    if (timer.running())
        return;
    std::vector<HotasRow> data;
    const auto keys = window->get_keyboard_rows();
    std::array<int, SDL_HOTAS_ACTIONS> keyIndices;
    keyIndices.fill(-1);
    for (size_t i = 0; i < keys->row_count(); ++i) {
        if (const auto key = keys->row_data(i)) {
            const int action = SdlFindHotasAction(key->id.data());
            if (action >= SDL_HOTAS_FIRST_KEY)
                keyIndices[action] = static_cast<int>(i);
        }
    }
    const auto add = [&](int action) {
        HotasRow row {};
        row.action = action;
        row.key_row = keyIndices[action];
        data.push_back(row);
        keyIndices[action] = -1;
    };
    for (int action = 0; action < SDL_HOTAS_FIRST_KEY; ++action)
        add(action);
    for (const char *id : {"fire-guns", "fire-missile", "afterburner", "next-target", "lock-target"})
        add(SdlFindHotasAction(id));
    for (int action = SDL_HOTAS_FIRST_KEY; action < SDL_HOTAS_ACTIONS; ++action) {
        if (keyIndices[action] >= 0)
            add(action);
    }
    rows = std::make_shared<slint::VectorModel<HotasRow>>(std::move(data));
    window->set_hotas_rows(rows);
    tick();
    timer.start(slint::TimerMode::Repeated, std::chrono::milliseconds(25), [this]() { tick(); });
}

void HotasSession::hide()
{
    if (!rows)
        return;
    timer.stop();
    window->set_hotas_learning(-1);
    SdlCloseHotasDevices();
    rows.reset();
}

void HotasSession::tick()
{
    SDL_JoystickUpdate();
    const int count = SdlRefreshHotasDevices();
    window->set_hotas_devices(count);
    const int action = window->get_hotas_learning();
    if (action >= 0 && (count == 0 ||
        SdlCaptureHotasControl(action < SDL_HOTAS_FIRST_KEY, &profile.bindings[action])))
        window->set_hotas_learning(-1);
    SDL_FlushEvents(SDL_JOYAXISMOTION, SDL_JOYDEVICEREMOVED);
    publish();
}

void HotasSession::publish()
{
    for (size_t i = 0; i < rows->row_count(); ++i) {
        auto row = *rows->row_data(i);
        const auto &binding = profile.bindings[row.action];
        const bool connected = SdlHotasInstance(&binding) >= 0;
        int level = 0;
        Sint16 value;
        if (connected && row.action < SDL_HOTAS_FIRST_KEY && SdlReadHotasAxis(&binding, &value))
            level = row.action == SDL_HOTAS_THROTTLE ? ((value + 32768) * 100 + 32767) / 65535
                                                     : value * 100 / 32767;
        else if (connected)
            level = SdlHotasButtonHeld(&binding) != 0;
        if (row.level == level && row.connected == connected && row.device == binding.name && row.kind == binding.kind &&
            row.direction == binding.direction && row.number == binding.index && row.occurrence == binding.occurrence)
            continue;
        row.device = binding.name;
        row.occurrence = binding.occurrence;
        row.kind = binding.kind;
        row.number = binding.index;
        row.direction = binding.direction;
        row.connected = connected;
        row.level = level;
        rows->set_row_data(i, row);
    }
}

}
