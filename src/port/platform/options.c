/* The launcher's options, one entry each: the command line, the settings
 * file (src/port/launcher/launcher_config.cpp) and the defaults all read
 * this table, in the settings file's order. */
#include "wc1.h"

#include "options.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const g_apszSdlLanguages[] = {"en", "es", "ja", "fr"};
static const char *const g_apszSdlJoystickModes[] = {
    "original", "4button-2axis", "4button-4axis", "custom", "steam-deck",
    "steam-controller", "hotas"
};
static const char *const g_apszSdlJoystickAxes[] = {
    "twin-stick-roll", "twin-stick-yaw", "hotas-yaw", "hotas-roll",
    "linear-throttle", "rudder-yaw", "rudder-roll"
};
static const char *const g_apszSdlAudioDevices[] = {"default", "adlib", "mt32"};

#define SDL_OPTION_AT(name) \
    .offset = offsetof(SdlLauncherOptions, name), \
    .size = sizeof(((SdlLauncherOptions *)0)->name)
#define SDL_OPTION_CHOICES(names) \
    .choices = names, .maximum = (int)SDL_arraysize(names) - 1

const SdlOption g_aSdlOptions[] = {
    {.key = "mt32_roms", .kind = SDL_OPTION_PATH, SDL_OPTION_AT(mt32Roms),
     .flag = "--mt32-roms=", .title = "MT-32 ROM folder"},
    {.key = "mt32_model", .kind = SDL_OPTION_NAME, SDL_OPTION_AT(mt32Model),
     .flag = "--mt32-model=", .title = "MT-32 model"},
    {.key = "language", SDL_OPTION_AT(language), SDL_OPTION_CHOICES(g_apszSdlLanguages),
     .flag = "--language=", .title = "language"},
    {.key = "fullscreen", SDL_OPTION_AT(fullscreen), .maximum = 1,
     .flag = "--fullscreen", .offFlag = "--windowed"},
    {.key = "autosave", SDL_OPTION_AT(autosave), .maximum = 1,
     .flag = "--autosave", .offFlag = "--no-autosave"},
    {.key = "enhanced_renderer", SDL_OPTION_AT(enhancedRenderer), .maximum = 1,
     .flag = "--enhanced"},
    {.key = "ega_dither", SDL_OPTION_AT(egaDither), .maximum = 1, .flag = "--ega"},
    {.key = "hires_hud_fonts", SDL_OPTION_AT(hiResHudFonts), .maximum = 1,
     .flag = "--hires-hud"},
    {.key = "frame_interpolation", SDL_OPTION_AT(frameInterpolation), .maximum = 1,
     .flag = "--interpolate"},
    /* Set on the command line by the original's c argument (launcher.c). */
    {.key = "cockpitless_view", SDL_OPTION_AT(cockpitlessView), .maximum = 1},
    {.key = "fair_asteroids", SDL_OPTION_AT(fairAsteroids), .maximum = 1,
     .flag = "--fair-asteroids"},
    {.key = "cheat_mode", SDL_OPTION_AT(cheatMode), .maximum = 1, .flag = "--cheats"},
    {.key = "joystick_rumble", SDL_OPTION_AT(joystickRumble), .maximum = 1,
     .flag = "--joystick-rumble"},
    {.key = "joystick_mode", SDL_OPTION_AT(joystickMode),
     SDL_OPTION_CHOICES(g_apszSdlJoystickModes), .flag = "--joystick-mode=",
     .title = "joystick mode"},
    {.key = "joystick_source", SDL_OPTION_AT(joystickSource),
     .maximum = SDL_PAD_SOURCE_STEAM_CONTROLLER},
    {.key = "joystick_axes", SDL_OPTION_AT(joystickAxes),
     SDL_OPTION_CHOICES(g_apszSdlJoystickAxes), .flag = "--joystick-axes=",
     .title = "joystick axes mode"},
    {.key = "joystick_dead_zone", SDL_OPTION_AT(joystickDeadZone),
     .defaultValue = SDL_JOYSTICK_DEAD_ZONE_ORIGINAL,
     .maximum = SDL_JOYSTICK_DEAD_ZONE_MAXIMUM, .flag = "--joystick-dead-zone=",
     .title = "joystick dead zone"},
    {.key = "joystick_mouse_turning", SDL_OPTION_AT(joystickMouseTurning), .maximum = 1,
     .flag = "--joystick-mouse-turning"},
    {.key = "gyro_aiming", SDL_OPTION_AT(gyroAiming), .maximum = 1, .flag = "--gyro-aiming"},
    {.key = "music_device", SDL_OPTION_AT(musicDevice),
     SDL_OPTION_CHOICES(g_apszSdlAudioDevices), .flag = "--music=", .title = "music"},
    {.key = "sound_device", SDL_OPTION_AT(soundDevice),
     .defaultValue = SDL_LAUNCHER_SOUND_UNSET, SDL_OPTION_CHOICES(g_apszSdlAudioDevices),
     .flag = "--sound=", .title = "sound"},
    {.key = "flight_fps", .kind = SDL_OPTION_FRAME_RATE, SDL_OPTION_AT(flightFpsHalves),
     .defaultValue = SDL_LAUNCHER_FLIGHT_FPS_NORMAL, .flag = "--flight-fps=",
     .title = "spaceflight frame rate"},
    /* Co-op (net/launch.h): --room=, --join=, --host-game and --callsign=
       set these (SdlNetLauncherArgument), two at once for a room or a host.
       The settings keep playing alone or in a room, whose code its guests
       must know. Hosting and joining over TCP are above the maximum, which
       the settings neither write nor read: they are one launch's choice, so
       that no later launch opens a port unasked. */
    {.key = "net_mode", SDL_OPTION_AT(netMode), .maximum = SDL_LAUNCHER_NET_ROOM},
    {.key = "net_where", .kind = SDL_OPTION_TEXT, SDL_OPTION_AT(netWhere)},
    {.key = "net_callsign", .kind = SDL_OPTION_TEXT, SDL_OPTION_AT(netCallsign)},
};

const size_t g_nSdlOptionCount = SDL_arraysize(g_aSdlOptions);

/* explicitOptions has a bit for each option. */
typedef char SdlOptionsFitExplicitBits[SDL_arraysize(g_aSdlOptions) <= 32 ? 1 : -1];

static int *SdlOptionNumber(SdlLauncherOptions *options, const SdlOption *option)
{
    return (int *)((char *)options + option->offset);
}

static char *SdlOptionText(SdlLauncherOptions *options, const SdlOption *option)
{
    return (char *)options + option->offset;
}

static int SdlOptionIndex(size_t field)
{
    size_t index;

    for (index = 0; index < SDL_arraysize(g_aSdlOptions); index++) {
        if (g_aSdlOptions[index].offset == field)
            return (int)index;
    }
    return -1;
}

void SdlSetDefaultOptions(SdlLauncherOptions *options)
{
    size_t index;

    memset(options, 0, sizeof(*options));
    for (index = 0; index < SDL_arraysize(g_aSdlOptions); index++) {
        if (g_aSdlOptions[index].kind == SDL_OPTION_NUMBER ||
            g_aSdlOptions[index].kind == SDL_OPTION_FRAME_RATE)
            *SdlOptionNumber(options, &g_aSdlOptions[index]) = g_aSdlOptions[index].defaultValue;
    }
}

const SdlOption *SdlFindOption(const char *key)
{
    size_t index;

    for (index = 0; index < SDL_arraysize(g_aSdlOptions); index++) {
        if (strcmp(g_aSdlOptions[index].key, key) == 0)
            return &g_aSdlOptions[index];
    }
    return NULL;
}

int SdlOptionGiven(const SdlLauncherOptions *options, size_t field)
{
    int index = SdlOptionIndex(field);

    return index >= 0 && (options->explicitOptions & (1u << index)) != 0;
}

void SdlMarkOptionGiven(SdlLauncherOptions *options, size_t field)
{
    int index = SdlOptionIndex(field);

    if (index >= 0)
        options->explicitOptions |= 1u << index;
}

const char *SdlOptionChoice(size_t field, int value)
{
    int index = SdlOptionIndex(field);

    if (index < 0 || g_aSdlOptions[index].choices == NULL || value < 0 ||
        value > g_aSdlOptions[index].maximum)
        return NULL;
    return g_aSdlOptions[index].choices[value];
}

/* A relative folder is kept absolute, since the game later changes into
 * GAMEDAT. */
static int SdlSetPathArgument(char *path, size_t size, const char *value)
{
    char current[PATH_MAX];

    if (value[0] == '\0')
        return 0;
    if (value[0] == '/' || value[0] == '\\' || value[1] == ':')
        return SDL_strlcpy(path, value, size) < size;
    return GetCurrentDirectoryA(sizeof(current), current) &&
        SDL_snprintf(path, size, "%s/%s", current, value) < (int)size;
}

static int SdlSetOptionArgument(SdlLauncherOptions *options, const SdlOption *option,
                                const char *value)
{
    char *end;
    long number;
    int choice;

    switch (option->kind) {
    case SDL_OPTION_NUMBER:
        if (option->choices != NULL) {
            for (choice = 0; choice <= option->maximum; choice++) {
                if (strcmp(value, option->choices[choice]) == 0) {
                    *SdlOptionNumber(options, option) = choice;
                    return 1;
                }
            }
            return 0;
        }
        number = strtol(value, &end, 10);
        if (end == value || *end != '\0' || number < 0 || number > option->maximum)
            return 0;
        *SdlOptionNumber(options, option) = (int)number;
        return 1;
    case SDL_OPTION_FRAME_RATE:
        number = SdlParseFlightFps(value);
        if (number < 0)
            return 0;
        *SdlOptionNumber(options, option) = (int)number;
        return 1;
    case SDL_OPTION_PATH:
        return SdlSetPathArgument(SdlOptionText(options, option), option->size, value);
    case SDL_OPTION_NAME:
    case SDL_OPTION_TEXT:
        return SDL_strlcpy(SdlOptionText(options, option), value, option->size) < option->size;
    }
    return 0;
}

static void SdlReportOptionArgument(const SdlOption *option, const char *value)
{
    char names[256];
    int choice;

    if (option->choices == NULL) {
        if (option->kind == SDL_OPTION_FRAME_RATE)
            fprintf(stderr, "Invalid %s: %s (%d to %d, in half steps).\n", option->title, value,
                    SDL_LAUNCHER_FLIGHT_FPS_MINIMUM / 2, SDL_LAUNCHER_FLIGHT_FPS_MAXIMUM / 2);
        else if (option->kind == SDL_OPTION_NUMBER)
            fprintf(stderr, "Invalid %s: %s (use 0 to %d).\n", option->title, value,
                    option->maximum);
        else
            fprintf(stderr, "Invalid %s: %s\n", option->title, value);
        return;
    }
    names[0] = '\0';
    for (choice = 0; choice <= option->maximum; choice++) {
        SDL_strlcat(names, choice == 0 ? "" : choice == option->maximum ? " or " : ", ",
                    sizeof(names));
        SDL_strlcat(names, option->choices[choice], sizeof(names));
    }
    fprintf(stderr, "Unknown %s: %s (use %s).\n", option->title, value, names);
}

int SdlParseOptionArgument(const char *argument, SdlLauncherOptions *options)
{
    const SdlOption *option;
    size_t length;
    size_t index;

    for (index = 0; index < SDL_arraysize(g_aSdlOptions); index++) {
        option = &g_aSdlOptions[index];
        if (option->flag == NULL)
            continue;
        length = strlen(option->flag);
        if (option->offFlag != NULL && strcmp(argument, option->offFlag) == 0) {
            *SdlOptionNumber(options, option) = 0;
        } else if (option->flag[length - 1] != '=') {
            if (strcmp(argument, option->flag) != 0)
                continue;
            *SdlOptionNumber(options, option) = 1;
        } else {
            if (strncmp(argument, option->flag, length) != 0)
                continue;
            if (!SdlSetOptionArgument(options, option, argument + length)) {
                SdlReportOptionArgument(option, argument + length);
                return -1;
            }
        }
        options->explicitOptions |= 1u << index;
        return 1;
    }
    return 0;
}
