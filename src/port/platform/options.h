/* The launcher's options, each defined once (options.c): its settings key,
 * its field in SdlLauncherOptions, its values and its command line. */
#ifndef SDL_PORT_OPTIONS_H
#define SDL_PORT_OPTIONS_H

#include "../launcher/launcher_api.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum SdlOptionKind {
    SDL_OPTION_NUMBER,     /* 0 to maximum: a switch, a choice or a number */
    SDL_OPTION_FRAME_RATE, /* half frames a second, written "20" or "18.5" */
    SDL_OPTION_PATH,       /* a folder, absolute in the settings */
    SDL_OPTION_NAME,       /* a libmt32emu machine id */
    SDL_OPTION_TEXT        /* a line typed: a room code, an address, a callsign */
} SdlOptionKind;

typedef struct SdlOption {
    const char *key; /* in launcher.ini's [launcher] section */
    SdlOptionKind kind;
    size_t offset;
    size_t size;
    int defaultValue;
    int maximum;
    /* "--name" sets a number to 1 and offFlag to 0; "--name=" takes a value,
       one of choices for a number. NULL when the option has none. */
    const char *flag;
    const char *offFlag;
    const char *const *choices;
    const char *title; /* for errors */
} SdlOption;

extern const SdlOption g_aSdlOptions[];
extern const size_t g_nSdlOptionCount;

#define SDL_OPTION_FIELD(name) offsetof(SdlLauncherOptions, name)

void SdlSetDefaultOptions(SdlLauncherOptions *options);
const SdlOption *SdlFindOption(const char *key);
/* Whether the command line gave the option in this field, which then takes
   precedence over the saved settings. */
int SdlOptionGiven(const SdlLauncherOptions *options, size_t field);
void SdlMarkOptionGiven(SdlLauncherOptions *options, size_t field);
/* 1 when argument set an option, 0 when it is not one, and -1, after a
   message, when its value is invalid. */
int SdlParseOptionArgument(const char *argument, SdlLauncherOptions *options);
/* The command line's name for a choice's value; NULL when out of range. */
const char *SdlOptionChoice(size_t field, int value);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_OPTIONS_H */
