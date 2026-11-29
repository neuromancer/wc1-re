/* Gyro aiming (gyro.c). */
#ifndef SDL_PORT_GYRO_H
#define SDL_PORT_GYRO_H

#include <SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The launcher's "Gyro aiming": a game controller's gyroscope turns the ship
   as far as the controller turns, on top of the sticks. */
void SdlSetGyroAiming(int enabled);
void SdlHandleGyroEvent(const SDL_ControllerSensorEvent *event);
/* players_flight_dynamics: adds what the controller turned since the last
   step to the player's pitch and yaw. */
void SdlApplyGyroAiming(void);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_GYRO_H */
