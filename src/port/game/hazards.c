/* The launcher's "Fairer asteroid fields", as WCAT, AllTinker's overhaul of
 * the DOS game, plays them: hazards come in less often, a rock aimed at the
 * player gives it time to react, and most others stay still. WC1 and SWC
 * share these fields; the title's flyby keeps the original's. */
#include "wc1.h"

#include "hazards.h"

static int g_bSdlFairAsteroids;

void SdlSetFairAsteroids(int enabled)
{
    g_bSdlFairAsteroids = enabled != 0;
}

static int SdlFairAsteroidsActive(void)
{
    return g_bSdlFairAsteroids && bIntroSecondaryScene == 0;
}

/* WCAT's values, then the original's. */
short SdlHazardMinimumTravelTime(void)
{
    return SdlFairAsteroidsActive() ? 48 : 7;
}

short SdlStillAsteroidChance(void)
{
    return SdlFairAsteroidsActive() ? 90 : 20;
}

short SdlHazardSpawnBias(void)
{
    return SdlFairAsteroidsActive() ? -4 : 30;
}
