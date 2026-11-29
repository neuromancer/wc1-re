/* Rumble on the joystick that flies (rumble.c). */
#ifndef SDL_PORT_RUMBLE_H
#define SDL_PORT_RUMBLE_H

#ifdef __cplusplus
extern "C" {
#endif

void SdlEnableJoystickRumble(void);
void SdlQueueJoystickWeaponRumble(int weaponType);
void SdlQueueJoystickDamageRumble(int damage);
void SdlQueueJoystickCollisionRumble(int collisionSpeed);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_RUMBLE_H */
