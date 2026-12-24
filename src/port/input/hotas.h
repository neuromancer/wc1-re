/* Device-specific flight bindings, shared by the game and the launcher's input recorder. */
#ifndef SDL_PORT_HOTAS_H
#define SDL_PORT_HOTAS_H

#include <SDL.h>
#include "keymap_actions.h"

#ifdef __cplusplus
extern "C" {
#endif

enum SdlHotasAction {
    SDL_HOTAS_PITCH, SDL_HOTAS_YAW, SDL_HOTAS_ROLL, SDL_HOTAS_THROTTLE,
    SDL_HOTAS_FIRST_KEY,
#define SDL_HOTAS_COUNT_KEY(...) + 1
    SDL_HOTAS_ACTIONS = SDL_HOTAS_FIRST_KEY SDL_KEYMAP_ACTION_LIST(SDL_HOTAS_COUNT_KEY)
#undef SDL_HOTAS_COUNT_KEY
};

enum SdlHotasControl { SDL_HOTAS_NONE, SDL_HOTAS_AXIS, SDL_HOTAS_BUTTON, SDL_HOTAS_HAT };

typedef struct SdlHotasBinding {
    char guid[33], name[128], serial[128], path[512];
    /* Zero for a unique model, otherwise its one-based occurrence. */
    int occurrence;
    int kind, index, direction;
} SdlHotasBinding;

typedef struct SdlHotasProfile {
    SdlHotasBinding bindings[SDL_HOTAS_ACTIONS];
} SdlHotasProfile;

const char *SdlHotasActionId(int action);
int SdlFindHotasAction(const char *id);
int SdlRefreshHotasDevices(void);
void SdlCloseHotasDevices(void);
SDL_JoystickID SdlHotasInstance(const SdlHotasBinding *binding);
int SdlReadHotasAxis(const SdlHotasBinding *binding, Sint16 *value);
int SdlHotasButtonHeld(const SdlHotasBinding *binding);
void SdlBeginHotasCapture(void);
int SdlCaptureHotasControl(int analog, SdlHotasBinding *binding);

#ifdef __cplusplus
}
#endif
#endif
