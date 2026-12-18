/* Headless checks for the ix mixer clock and bulk sound cleanup. */
#include "ix.h"
#include <stdlib.h>

static void Require(bool condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "%s\n", message);
        exit(EXIT_FAILURE);
    }
}

static unsigned int mixedFrames;
static unsigned int mixerTick;
static SDL_sem *clockChecked;

static void CountFrames(void *buffer, unsigned int bytes)
{
    unsigned int frames = bytes / (2 * sizeof(short));

    Require(mixerTick == mixedFrames / 1470, "ix clock must follow mixed frames");
    Require(frames < 1470, "Expected several callbacks per ix tick");
    SDL_memset(buffer, 0, bytes);
    mixedFrames += frames;
    if (mixedFrames / 1470 >= 3)
        SDL_SemPost(clockChecked);
}

static void CheckMixerClock(void)
{
    CRITICAL_SECTION lock;

    InitializeCriticalSection(&lock);
    for (int renderAhead = 0; renderAhead <= 1; renderAhead++) {
        mixedFrames = mixerTick = 0;
        clockChecked = SDL_CreateSemaphore(0);
        Require(clockChecked && SdlStartAudio(CountFrames, &lock, &mixerTick, renderAhead),
                "Cannot start dummy mixer");
        Require(SDL_SemWaitTimeout(clockChecked, 5000) == 0, "Dummy mixer stalled");
        SdlStopAudio();
        SDL_DestroySemaphore(clockChecked);
        Require(mixerTick == mixedFrames / 1470, "Wrong final ix tick");
    }
    DeleteCriticalSection(&lock);
}

int main(void)
{
    short pcm[16] = {};

    SDL_SetMainReady();
    Require(SDL_setenv("SDL_AUDIODRIVER", "dummy", 1) == 0, "Cannot select dummy audio");
    CheckMixerClock();
    ix_system_delete_all_sounds();
    Require(ix_system_init() == 0, "Cannot initialize ix audio");

    EnterCriticalSection(&csMixer);
    ix_system_set_voice_count(1);
    IxSample *sample = ix_system_new_sample();
    Require(sample && sample->ix_sample_load_raw(pcm, sizeof(pcm), 22050, 16, 1) == 0,
            "Cannot load test sample");
    sample->flags |= IX_SAMPLE_LOOPING;
    IxSound *playing = ix_system_new_sound(sample);
    IxSound *queued = ix_system_new_sound(sample);
    IxSound *idle = ix_system_new_sound(sample);
    Require(playing && queued && idle, "Cannot allocate test sounds");
    queued->ix_sound_set_delete_on_stop(1);
    ix_sound_start(playing);
    ix_sound_start(queued);
    Require(pPlayingSoundList == playing && pQueuedSoundList == queued && pIdleSoundList == idle,
            "Expected one playing, one queued and one idle sound");
    Require(nActiveVoices == 1 && (ix_dspv_get_flags(0) & IX_VOICE_ACTIVE),
            "Expected one active mixer voice");
    LeaveCriticalSection(&csMixer);

    ix_system_delete_all_sounds();
    Require(!pQueuedSoundList && !pPlayingSoundList && !pIdleSoundList,
            "Sound lists must be empty after cleanup");
    Require(nActiveVoices == 0 && !(ix_dspv_get_flags(0) & IX_VOICE_ACTIVE),
            "Mixer voice must be inactive before deleting samples");
    ix_system_delete_all_samples();
    ix_system_shutdown();
    SDL_Quit();
    return 0;
}
