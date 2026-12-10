/* Co-op for a port built without it (no MODERN_NET=1): every call leaves
 * the game to itself, as wc1-re-mp's do without a session, and the co-op
 * options are refused. */
#include "net/launch.h"
#include "net/net.h"

#include <stdio.h>
#include <string.h>

int SdlNetSessionRunning(void)
{
    return 0;
}

int SdlNetDirectMission(int *series, int *mission)
{
    return 0;
}

int SdlNetFlyDirectMission(int campaign)
{
    return 0;
}

int SdlNetBarracks(void)
{
    return 0;
}

void SdlNetMissionStarting(void)
{
}

void SdlNetFrameTop(void)
{
}

void SdlNetStatusCheck(void)
{
}

void SdlNetMissionEnded(void)
{
}

void SdlNetVictoryCalc(void)
{
}

long SdlNetFrameInterval(long interval)
{
    return interval;
}

void SdlNetTick(void)
{
}

int SdlNetChatEvent(const union SDL_Event *event)
{
    return 0;
}

int SdlNetDamage(short attacker, short victim, short *damage,
                 const struct FixedVector *direction, int *result)
{
    return 0;
}

int SdlNetExplode(short attacker, short victim, int *result)
{
    return 0;
}

int SdlNetOutcomeDecided(void)
{
    return 0;
}

int SdlNetRemoveObject(short obj)
{
    return 0;
}

int SdlNetFireWeapon(short obj, short weapon, int *result)
{
    return 0;
}

int SdlNetInitShip(short missionShip, short navPoint, short *result)
{
    return 0;
}

int SdlNetSkipSphereShapes(const struct MissionNavPoint *navPoint)
{
    return 0;
}

int SdlNetSkipIntelligence(short obj)
{
    return 0;
}

int SdlNetSkipApproachSpeed(short ship)
{
    return 0;
}

int SdlNetKeepFarShip(short obj)
{
    return 0;
}

int SdlNetSkipCommMessage(short obj)
{
    return 0;
}

int SdlNetAutopilotAllowed(void)
{
    return 1;
}

void SdlNetAutopilotBegin(int view, int obj, short frames)
{
}

void SdlNetAutopilotFinished(void)
{
}

int SdlNetLandingFacing(void)
{
    return 0;
}

short SdlNetWreckTime(int type, short time)
{
    return time;
}

int SdlNetLauncherArgument(const char *argument, struct SdlLauncherOptions *options)
{
    if (strncmp(argument, "--room=", 7) != 0 && strncmp(argument, "--join=", 7) != 0 &&
        strcmp(argument, "--host-game") != 0 && strncmp(argument, "--callsign=", 11) != 0 &&
        strncmp(argument, "--password=", 11) != 0 && strcmp(argument, "--pause-forever") != 0)
        return 0;
    fprintf(stderr, "%s: this build has no co-op; make it with MODERN_NET=1.\n", argument);
    return -1;
}

int SdlNetApplyLauncherOptions(const struct SdlLauncherOptions *options)
{
    return 1;
}
