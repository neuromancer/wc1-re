/* Capture each flight action from any attached SDL joystick. */
#ifndef SDL_PORT_LAUNCHER_HOTAS_H
#define SDL_PORT_LAUNCHER_HOTAS_H

#include "launcher.h"
#include "../input/hotas.h"

namespace wc1_launcher {

class HotasSession {
public:
    HotasSession(const slint::ComponentHandle<LauncherWindow> &window, SdlHotasProfile &profile);
    void hide();

private:
    void show();
    void tick();
    void publish();
    slint::ComponentHandle<LauncherWindow> window;
    SdlHotasProfile &profile;
    slint::Timer timer;
    std::shared_ptr<slint::VectorModel<HotasRow>> rows;
};

}
#endif
