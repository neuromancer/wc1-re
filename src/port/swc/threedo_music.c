/* The 3DO release's music: the soundbank's music.N sequences played on its
 * sampled General MIDI instruments, mixed into the SWC audio callback. */
#include "threedo.h"
#include "platform/compat.h"

#include <string.h>

#define SWC_3DO_TRACKS 67
#define SWC_3DO_VOICES 24

/* A sequence is a BE32 event count, then 12-byte events: the tick (240 a
 * beat), then 0x00 with slot, program and slot volume, then velocity, pan,
 * note and type (1 on, 2 off). Tempo events start 0x9f and carry the beats a
 * minute in their ninth byte, with type 7. */
typedef struct Swc3doEvent {
    uint32_t tick;
    uint8_t type;
    uint8_t slot;
    uint8_t program;
    uint8_t volume;
    uint8_t velocity;
    uint8_t pan;
    uint8_t note;
} Swc3doEvent;

typedef struct Swc3doTrack {
    Swc3doEvent *events;
    size_t count;
} Swc3doTrack;

typedef struct Swc3doVoice {
    const SwcSound *sound;
    uint64_t position; /* 32.32 samples. */
    uint64_t step;
    float left;
    float right;
    uint32_t age;
    uint8_t slot;
    uint8_t note;
    uint8_t released;
} Swc3doVoice;

static SwcSound swc3doInstruments[256];
static Swc3doTrack swc3doTracks[SWC_3DO_TRACKS];
static Swc3doVoice swc3doVoices[SWC_3DO_VOICES];
static const Swc3doTrack *swc3doTrack;
static size_t swc3doEvent;
static uint64_t swc3doTick; /* 32.32 ticks. */
static uint32_t swc3doTempo;
static uint32_t swc3doAge;
static float swc3doGain;

/* The instruments the 3DO loads, by the IDs its sequences use: General MIDI
 * programs, then its drums from 128. */
static const struct {
    uint8_t id;
    const char *member;
} swc3doInstrumentNames[] = {
    {0, "inst-acoupiano1"}, {11, "inst-vibe1"}, {35, "inst-fretless1"},
    {45, "inst-pizzicato"}, {46, "inst-harp1"}, {47, "inst-timpani"},
    {48, "inst-strsect1"}, {49, "inst-strsect2"}, {55, "inst-orchehit"},
    {58, "inst-tuba"}, {60, "inst-frhorn1"}, {62, "inst-synbrass1"},
    {63, "inst-synbrass2"}, {68, "inst-oboe"}, {71, "inst-clarinet1"},
    {72, "inst-piccolo1"}, {73, "inst-flute1"}, {80, "inst-squarewave"},
    {88, "inst-newage"}, {112, "inst-tinkbell"}, {117, "inst-melodictom"},
    {137, "perc-kickdrum1"}, {138, "perc-sidestick"}, {139, "perc-snaredrum1"},
    {143, "perc-closedhihat"}, {144, "perc-lowtom1"}, {147, "perc-openhihat"},
    {148, "perc-midtom1"}, {150, "perc-crashcymbal1"}, {151, "perc-hightom1"},
    {152, "perc-ridecymbal1"}
};

/* The Mac's QuickTime tracks and the sequences they were converted from.
 * DULLPATR is the Mac's own; the 3DO's slot for it repeats FLYINGTO. */
static const struct {
    const char *name;
    uint8_t track;
} swc3doTrackNames[] = {
    {"INTRO.MooV", 0}, {"FANFARE.MooV", 1}, {"ARCADEVI.MooV", 2}, {"ARCADEDE.MooV", 3},
    {"ARCADETH.MooV", 4}, {"RECROOM.MooV", 5}, {"BARRACKS.MooV", 6}, {"BRIEFIN0.MooV", 7},
    {"BRIEFIN1.MooV", 8}, {"BRIEFING.MooV", 9}, {"SCRAMBLE.MooV", 10}, {"SEARCH.MooV", 11},
    {"DULLPATR.MooV", 12}, {"FLYINGTO.MooV", 13}, {"STRIKEMI.MooV", 14},
    {"GOALLINE.MooV", 15}, {"ALLYKILL.MooV", 16}, {"BEINGTAI.MooV", 17},
    {"ENEMYACE.MooV", 18}, {"FLOUNDER.MooV", 19}, {"REGULARC.MooV", 20},
    {"OVERALLV.MooV", 21}, {"INTENSEC.MooV", 22}, {"TARGETHI.MooV", 23},
    {"MISSLETR.MooV", 24}, {"TAILINGA.MooV", 25}, {"YOURWING.MooV", 26},
    {"MINORBRA.MooV", 27}, {"MAJORBRA.MooV", 28}, {"RETURNI0.MooV", 29},
    {"RETURNI1.MooV", 30}, {"RETURNIN.MooV", 31}, {"LANDING.MooV", 32},
    {"GOODDAMA.MooV", 33}, {"GRIMORES.MooV", 34}, {"DEBRIEF0.MooV", 35},
    {"DEBRIEFI.MooV", 36}, {"MEDALCE0.MooV", 37}, {"MEDALCE1.MooV", 38},
    {"MEDALCER.MooV", 39}, {"EJECT-IM.MooV", 40}, {"EJECT-LO.MooV", 41},
    {"FUNERAL.MooV", 42}, {"EXTRALON.MooV", 43}, {"OVERALLD.MooV", 44},
    {"COMMANDE.MooV", 45}, {"ARMOR.MooV", 46}, {"DOCKING.MooV", 47},
    {"MID2LOSE.MooV", 48}, {"DREAM.MooV", 49}, {"MID2WIN.MooV", 50},
    {"EXETER.MooV", 51}, {"FLYBY.MooV", 52}, {"FUELING.MooV", 53},
    {"KILLBASE.MooV", 54}, {"LASTRITE.MooV", 55}, {"REVIEW.MooV", 56},
    {"TOP.MooV", 58}, {"VICTORY.MooV", 59}, {"SUPRWNG1.MooV", 60},
    {"SUPRWNG2.MooV", 61}, {"SUPRWNG3.MooV", 62}, {"SUPRWNG4.MooV", 63},
    {"KILRATHI.MooV", 64}, {"ATTACK.MooV", 65}, {"SHCKWAVE.MooV", 66}
};

static uint32_t SwcMusicWord(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 |
           (uint32_t)bytes[2] << 8 | bytes[3];
}

/* Keeps notes and tempo changes in order. A sequence with any other event,
 * such as the broken music.57, stays silent. */
static int SwcRead3doTrack(const uint8_t *data, size_t size, Swc3doTrack *track)
{
    const uint8_t *event;
    uint32_t count;
    uint32_t index;
    uint32_t previous = 0;
    uint8_t type;

    if (size < 4 || (count = SwcMusicWord(data)) > (size - 4) / 12)
        return -1;
    track->events = SDL_calloc(count != 0 ? count : 1, sizeof(*track->events));
    if (track->events == NULL)
        return SDL_OutOfMemory();
    for (index = 0; index < count; index++) {
        event = data + 4 + (size_t)index * 12;
        type = event[11];
        if (SwcMusicWord(event) < previous || (type != 1 && type != 2 && type != 7 && type != 8) ||
            (type == 7 && (event[4] != 0x9f || event[8] == 0))) {
            SDL_free(track->events);
            SDL_zero(*track);
            return -1;
        }
        previous = SwcMusicWord(event);
        if (type == 8)
            continue;
        track->events[track->count++] = (Swc3doEvent){previous, type, event[5], event[6],
            event[7], event[8], event[9], event[10]};
    }
    return 0;
}

void SwcFree3doMusic(void)
{
    size_t index;

    for (index = 0; index < SDL_arraysize(swc3doInstruments); index++) {
        SDL_free(swc3doInstruments[index].samples.data);
        SDL_zero(swc3doInstruments[index]);
    }
    for (index = 0; index < SWC_3DO_TRACKS; index++) {
        SDL_free(swc3doTracks[index].events);
        SDL_zero(swc3doTracks[index]);
    }
    SDL_zeroa(swc3doVoices);
    swc3doTrack = NULL;
}

int SwcInit3doMusic(void)
{
    const SwcIdirMember *member;
    SwcIdir bank;
    char path[4096];
    char name[32];
    size_t index;

    SwcFree3doMusic();
    if (!SdlResolvePath("gamedat/soundbank", path, sizeof(path)) ||
        SwcOpenIdir(path, &bank) != 0)
        return -1;
    for (index = 0; index < SDL_arraysize(swc3doInstrumentNames); index++) {
        member = SwcFindIdirMember(&bank, swc3doInstrumentNames[index].member);
        if (member == NULL || SwcRead3doSound(bank.file.data + member->offset, member->size,
                &swc3doInstruments[swc3doInstrumentNames[index].id]) != 0) {
            SDL_SetError("Cannot read the 3DO instrument %s", swc3doInstrumentNames[index].member);
            SwcCloseIdir(&bank);
            SwcFree3doMusic();
            return -1;
        }
    }
    for (index = 0; index < SWC_3DO_TRACKS; index++) {
        SDL_snprintf(name, sizeof(name), "music.%u", (unsigned int)index);
        member = SwcFindIdirMember(&bank, name);
        if (member != NULL &&
            SwcRead3doTrack(bank.file.data + member->offset, member->size, &swc3doTracks[index]) != 0)
            SDL_ClearError();
    }
    SwcCloseIdir(&bank);
    return 0;
}

/* Called under the audio device's lock. */
int SwcPlay3doMusic(const char *name, float gain)
{
    const Swc3doTrack *track = NULL;
    size_t index;

    for (index = 0; index < SDL_arraysize(swc3doTrackNames); index++) {
        if (strcmp(name, swc3doTrackNames[index].name) == 0)
            track = &swc3doTracks[swc3doTrackNames[index].track];
    }
    swc3doGain = gain;
    if (track == NULL || track->count == 0) {
        swc3doTrack = NULL;
        return -1;
    }
    if (track != swc3doTrack) {
        swc3doTrack = track;
        swc3doEvent = 0;
        swc3doTick = 0;
        swc3doTempo = 120;
        SDL_zeroa(swc3doVoices);
    }
    return 0;
}

/* Called under the audio device's lock. */
void SwcStop3doMusic(void)
{
    swc3doTrack = NULL;
    SDL_zeroa(swc3doVoices);
}

static void SwcStart3doNote(const Swc3doEvent *event)
{
    const SwcSound *sound = &swc3doInstruments[event->program];
    Swc3doVoice *voice = &swc3doVoices[0];
    double pan = event->pan / 255.0 * 1.5707963267948966;
    double gain = event->velocity / 127.0 * event->volume / 255.0;
    size_t index;

    if (sound->samples.data == NULL)
        return;
    /* A free voice, else the oldest. */
    for (index = 0; index < SWC_3DO_VOICES; index++) {
        if (swc3doVoices[index].sound == NULL) {
            voice = &swc3doVoices[index];
            break;
        }
        if (swc3doVoices[index].age < voice->age)
            voice = &swc3doVoices[index];
    }
    voice->sound = sound;
    voice->position = 0;
    voice->step = (uint64_t)(sound->rate / 65536.0 / 48000.0 *
        SDL_pow(2.0, (event->note - sound->baseNote) / 12.0) * 4294967296.0);
    voice->left = (float)(gain * SDL_cos(pan));
    voice->right = (float)(gain * SDL_sin(pan));
    voice->age = ++swc3doAge;
    voice->slot = event->slot;
    voice->note = event->note;
    voice->released = 0;
}

/* Note off ends a sustain loop; the sample plays on to its end. */
static void SwcRelease3doNote(const Swc3doEvent *event)
{
    size_t index;

    for (index = 0; index < SWC_3DO_VOICES; index++) {
        if (swc3doVoices[index].sound != NULL && swc3doVoices[index].slot == event->slot &&
            swc3doVoices[index].note == event->note)
            swc3doVoices[index].released = 1;
    }
}

/* Audio callback only: adds the playing sequence to interleaved stereo. A
 * finished sequence starts again, as the Mac's QuickTime tracks do. */
void SwcMix3doMusic(float *samples, int frames)
{
    const Swc3doEvent *event;
    Swc3doVoice *voice;
    const int16_t *data;
    uint64_t sampleCount;
    uint64_t at;
    float value;
    int frame;
    size_t index;

    if (swc3doTrack == NULL)
        return;
    for (frame = 0; frame < frames; frame++) {
        while (swc3doEvent < swc3doTrack->count &&
               swc3doTrack->events[swc3doEvent].tick <= swc3doTick >> 32) {
            event = &swc3doTrack->events[swc3doEvent++];
            if (event->type == 7)
                swc3doTempo = event->velocity;
            else if (event->type == 1 && event->velocity != 0)
                SwcStart3doNote(event);
            else
                SwcRelease3doNote(event);
        }
        if (swc3doEvent == swc3doTrack->count) {
            swc3doEvent = 0;
            swc3doTick = 0;
            swc3doTempo = 120;
            SDL_zeroa(swc3doVoices);
            continue;
        }
        swc3doTick += (uint64_t)(swc3doTempo * 4 * 4294967296.0 / 48000);
        for (index = 0; index < SWC_3DO_VOICES; index++) {
            voice = &swc3doVoices[index];
            if (voice->sound == NULL)
                continue;
            data = (const int16_t *)voice->sound->samples.data;
            sampleCount = voice->sound->samples.size / 2;
            at = voice->position >> 32;
            if (!voice->released && voice->sound->loopEnd > voice->sound->loopStart &&
                at >= voice->sound->loopEnd) {
                voice->position -= (uint64_t)(voice->sound->loopEnd - voice->sound->loopStart) << 32;
                at = voice->position >> 32;
            }
            if (at + 1 >= sampleCount) {
                voice->sound = NULL;
                continue;
            }
            value = data[at] + (data[at + 1] - data[at]) *
                (float)(voice->position & 0xffffffffU) / 4294967296.0f;
            samples[frame * 2] += value * voice->left * swc3doGain / 32768.0f;
            samples[frame * 2 + 1] += value * voice->right * swc3doGain / 32768.0f;
            voice->position += voice->step;
        }
    }
}
