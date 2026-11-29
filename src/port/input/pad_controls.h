/* The Custom joystick mode in play (pad_controls.c). */
#ifndef SDL_PORT_PAD_CONTROLS_H
#define SDL_PORT_PAD_CONTROLS_H

#include <SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The Custom joystick mode's "control=function" lines (src/port/input/pad_bindings.h),
 * after the axis layout, whose bindings are the defaults. */
void SdlSetPadBindings(const char *bindings);
/* get_player_input: the Custom mode takes the left stick's steps in flight. */
void SdlTakeFlightStickSample(void);
/* The keys the Custom mode's held buttons hold in flight, given the keys that are. */
const Uint8 *SdlPadKeyboardState(const Uint8 *keys);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_PAD_CONTROLS_H */
