/* Fairer asteroid fields (hazards.c). */
#ifndef SDL_PORT_HAZARDS_H
#define SDL_PORT_HAZARDS_H

#ifdef __cplusplus
extern "C" {
#endif

/* The launcher's "Fairer asteroid fields". */
void SdlSetFairAsteroids(int enabled);
/* init_hazard: the fewest steps a rock aimed at the player takes to reach
   it. */
short SdlHazardMinimumTravelTime(void);
/* init_hazard: the chance in 100 that a rock not aimed at the player stays
   still. */
short SdlStillAsteroidChance(void);
/* update_hazards: added to the player's speed against a roll of 0 to 215
   that brings in a new hazard. */
short SdlHazardSpawnBias(void);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_HAZARDS_H */
