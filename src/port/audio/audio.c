#include "wc1sdl.h"
#include "sdl2-re/audio.h"

#define SDL_PORT_AUDIO_RATE 22050U
#define SDL_PORT_IX_TICK_FRAMES (SDL_PORT_AUDIO_RATE / 15U)
#define SDL_PORT_AUDIO_BLOCK_FRAMES 256U
#define SDL_PORT_AUDIO_MIN_BLOCKS 4U
/* SDL_AudioSpec can describe a device buffer of up to 65535 frames. */
#define SDL_PORT_AUDIO_MAX_BLOCKS (65536U / SDL_PORT_AUDIO_BLOCK_FRAMES)

static SDL_AudioDeviceID g_wAudioDevice;
static SdlAudioMixer g_pAudioMixer;
static CRITICAL_SECTION *g_pAudioCriticalSection;
static unsigned int *g_pAudioTick;
static unsigned int g_nAudioTickFrames;
static short mixBlocks[SDL_PORT_AUDIO_MAX_BLOCKS][SDL_PORT_AUDIO_BLOCK_FRAMES * 2];
static SDL_sem *freeBlocks;
static SDL_sem *readyBlocks;
static SDL_Thread *mixThread;
static SDL_atomic_t stopMixThread;
static unsigned int readBlock;
static unsigned int readOffset;
static unsigned int activeBlocks;
static unsigned int burstBytes;
static unsigned int previousBurstBytes;
static Uint32 lastReadTick;
static Uint8 *voicePcm;
static Uint32 voiceBytes;
static Uint32 voicePosition;
static Uint32 voiceBufferStart;
static Uint32 voiceBufferTick;
/* Cumulative voiced 20 ms windows, measured before music/effects are mixed. */
static Uint32 *voiceMouthTimes;
static Uint32 voiceMouthCount;

/* WingLoader's recordings are full scale: 8 dB down keeps speech just
 * above the music, without clipping. */
#define SDL_VOICE_VOLUME 51 /* of SDL_MIX_MAXVOLUME's 128: -8 dB */

static void SdlMixGameAudio(Uint8 *stream, unsigned int bytes)
{
    unsigned int frames = bytes / (sizeof(short) * 2U);

    EnterCriticalSection(g_pAudioCriticalSection);
    g_pAudioMixer(stream, bytes);
    SdlMixOriginFxMusic((short *)stream, frames);
    if (g_pAudioTick != 0) {
        g_nAudioTickFrames += frames;
        *g_pAudioTick += g_nAudioTickFrames / SDL_PORT_IX_TICK_FRAMES;
        g_nAudioTickFrames %= SDL_PORT_IX_TICK_FRAMES;
    }
    LeaveCriticalSection(g_pAudioCriticalSection);
}

/* PipeWire can need its next buffer sooner than a synth can render a block. */
static int SdlRenderAudio(void *userData)
{
    unsigned int block = 0;

    (void)userData;
    while (SDL_SemWait(freeBlocks) == 0 && !SDL_AtomicGet(&stopMixThread)) {
        SdlMixGameAudio((Uint8 *)mixBlocks[block], sizeof(mixBlocks[block]));
        SDL_SemPost(readyBlocks);
        block = (block + 1) % SDL_PORT_AUDIO_MAX_BLOCKS;
    }
    return 0;
}

static void SdlStopMixThread(void)
{
    if (mixThread != 0) {
        SDL_AtomicSet(&stopMixThread, 1);
        SDL_SemPost(freeBlocks);
        SDL_WaitThread(mixThread, 0);
        mixThread = 0;
    }
    if (freeBlocks != 0) {
        SDL_DestroySemaphore(freeBlocks);
        freeBlocks = 0;
    }
    if (readyBlocks != 0) {
        SDL_DestroySemaphore(readyBlocks);
        readyBlocks = 0;
    }
}

static void SdlReadMixedAudio(Uint8 *stream, unsigned int bytes)
{
    Uint32 now = SDL_GetTicks();
    unsigned int neededBlocks;

    /* SDL can pull several blocks back to back for one device period. Keep
     * that burst ready for its next period, with one block being rendered. */
    if (now - lastReadTick >=
        SDL_PORT_AUDIO_BLOCK_FRAMES * 1000U / (2U * SDL_PORT_AUDIO_RATE)) {
        previousBurstBytes = burstBytes;
        burstBytes = 0;
    }
    lastReadTick = now;
    burstBytes = SDL_min(burstBytes + bytes, sizeof(mixBlocks));
    neededBlocks = 1U + (SDL_max(previousBurstBytes, burstBytes) +
                         sizeof(mixBlocks[0]) - 1U) / sizeof(mixBlocks[0]);
    neededBlocks = SDL_clamp(neededBlocks, SDL_PORT_AUDIO_MIN_BLOCKS, SDL_PORT_AUDIO_MAX_BLOCKS);
    while (activeBlocks < neededBlocks) {
        activeBlocks++;
        SDL_SemPost(freeBlocks);
    }

    while (bytes != 0) {
        unsigned int count;

        if (readOffset == 0 && SDL_SemTryWait(readyBlocks) != 0) {
            SDL_memset(stream, 0, bytes);
            return;
        }
        count = SDL_min(bytes, sizeof(mixBlocks[0]) - readOffset);
        SDL_memcpy(stream, (Uint8 *)mixBlocks[readBlock] + readOffset, count);
        stream += count;
        bytes -= count;
        readOffset += count;
        if (readOffset == sizeof(mixBlocks[0])) {
            readOffset = 0;
            readBlock = (readBlock + 1) % SDL_PORT_AUDIO_MAX_BLOCKS;
            if (activeBlocks > neededBlocks)
                activeBlocks--;
            else
                SDL_SemPost(freeBlocks);
        }
    }
}

/* The device lock guards the voice cursor at the point of playback. */
static void SdlAudioCallback(void *userData, Uint8 *stream, int bytes)
{
    (void)userData;
    if (mixThread != 0)
        SdlReadMixedAudio(stream, (unsigned int)bytes);
    else
        SdlMixGameAudio(stream, (unsigned int)bytes);
    if (voicePosition < voiceBytes) {
        Uint32 count = SDL_min((Uint32)bytes, voiceBytes - voicePosition);
        voiceBufferStart = voicePosition;
        voiceBufferTick = SDL_GetTicks();
        SDL_MixAudioFormat(stream, voicePcm + voicePosition, AUDIO_S16SYS,
                           count, SDL_VOICE_VOLUME);
        voicePosition += count;
    }
}

int SdlStartAudio(SdlAudioMixer mixer, CRITICAL_SECTION *criticalSection,
                  unsigned int *tick, int renderAhead)
{
    SDL_AudioSpec desired;

    if (g_wAudioDevice != 0)
        return TRUE;
    if (mixer == 0 || criticalSection == 0 || criticalSection->mutex == 0)
        return FALSE;
    SDL_zero(desired);
    desired.freq = SDL_PORT_AUDIO_RATE;
    desired.format = AUDIO_S16SYS;
    desired.channels = 2;
    desired.samples = SDL_PORT_AUDIO_BLOCK_FRAMES;
    desired.callback = SdlAudioCallback;
    g_pAudioMixer = mixer;
    g_pAudioCriticalSection = criticalSection;
    g_pAudioTick = tick;
    g_nAudioTickFrames = 0;
    if (renderAhead) {
        readBlock = readOffset = 0;
        activeBlocks = SDL_PORT_AUDIO_MIN_BLOCKS;
        burstBytes = previousBurstBytes = 0;
        lastReadTick = 0;
        SDL_AtomicSet(&stopMixThread, 0);
        freeBlocks = SDL_CreateSemaphore(0);
        readyBlocks = SDL_CreateSemaphore(0);
        if (freeBlocks != 0 && readyBlocks != 0)
            mixThread = SDL_CreateThread(SdlRenderAudio, "WC1 mixer", 0);
        if (mixThread == 0)
            SdlStopMixThread();
    }
    g_wAudioDevice = SdlOpenAudioOutput(&desired);
    if (g_wAudioDevice == 0) {
        SdlStopMixThread();
        g_pAudioMixer = 0;
        g_pAudioCriticalSection = 0;
        g_pAudioTick = 0;
        return FALSE;
    }
    /* The shared device starts playing on open. Release the mixer once it succeeds. */
    if (mixThread != 0) {
        unsigned int block;
        for (block = 0; block < SDL_PORT_AUDIO_MIN_BLOCKS; block++)
            SDL_SemPost(freeBlocks);
    }
    return TRUE;
}

void SdlStopAudio(void)
{
    SdlCloseAudioOutput(g_wAudioDevice);
    g_wAudioDevice = 0;
    SdlStopMixThread();
    SdlStopVoice();
    g_pAudioMixer = 0;
    g_pAudioCriticalSection = 0;
    g_pAudioTick = 0;
}

void SdlStopVoice(void)
{
    if (g_wAudioDevice)
        SDL_LockAudioDevice(g_wAudioDevice);
    SDL_free(voicePcm);
    SDL_free(voiceMouthTimes);
    voicePcm = 0;
    voiceMouthTimes = 0;
    voiceMouthCount = 0;
    voiceBytes = voicePosition = 0;
    voiceBufferStart = voiceBufferTick = 0;
    if (g_wAudioDevice)
        SDL_UnlockAudioDevice(g_wAudioDevice);
}

/* The callback cursor is ahead of playback by up to one output buffer. */
static Uint32 SdlVoicePlaybackPosition(void)
{
    Uint64 elapsed = (Uint64)(Uint32)(SDL_GetTicks() - voiceBufferTick) * 22050 / 1000 * 4;
    return voiceBufferStart + (Uint32)SDL_min(elapsed, voicePosition - voiceBufferStart);
}

int SdlVoicePlaying(void)
{
    int playing;
    if (!g_wAudioDevice)
        return 0;
    SDL_LockAudioDevice(g_wAudioDevice);
    playing = SdlVoicePlaybackPosition() < voiceBytes;
    SDL_UnlockAudioDevice(g_wAudioDevice);
    return playing;
}

/* Mouth scripts hold at most 79 commands. Their '$', frame 9, is a smile:
 * friendly lines end on one ("Yes, sir! You won't be sorry!"), a few smile
 * at a pause, and listening faces smile with it. */
#define SDL_VOICE_SCRIPT_LIMIT 158
#define SDL_VOICE_SMILE 9

/* The mouth at a pause, at tick `at` of `total`: the script's smile near
 * there, at its start or at its end, else -1 for the face's own. */
static short SdlVoiceRestFrame(const short *commands, Uint32 at, Uint32 total)
{
    Uint32 elapsed = 0;
    Uint32 i;

    for (i = 0; i < SDL_VOICE_SCRIPT_LIMIT && commands[i] >= 0; i += 2) {
        if (commands[i] < SDL_VOICE_SMILE) {
            elapsed += SDL_max(1, commands[i + 1]);
        } else if (commands[i] == SDL_VOICE_SMILE &&
                   (at == 0 ? elapsed == 0
                    : at >= total ? elapsed + 2 >= total
                    : elapsed + 3 >= at && elapsed <= at + 3)) {
            return SDL_VOICE_SMILE;
        }
    }
    return -1;
}

/* The speaker's mouth while the recording plays: the phoneme shapes,
 * retimed to the recording's sound, and the script's rest at pauses (#45). */
short SdlVoiceMouthFrame(const short *commands, short fallback)
{
    Uint32 position, window, total = 0, target, spoken, said, i;
    short frame;

    if (!g_wAudioDevice)
        return fallback;
    for (i = 0; i < SDL_VOICE_SCRIPT_LIMIT && commands[i] >= 0; i += 2)
        if (commands[i] < SDL_VOICE_SMILE)
            total += SDL_max(1, commands[i + 1]);
    SDL_LockAudioDevice(g_wAudioDevice);
    position = SdlVoicePlaybackPosition() / 4;
    window = position / 441;
    said = voiceMouthTimes != 0 ? voiceMouthTimes[voiceMouthCount] : 0;
    if (!voiceBytes) {
        frame = fallback;
    } else if (!voicePosition) {
        frame = SdlVoiceRestFrame(commands, 0, total);
    } else if (position >= voiceBytes / 4 || window >= voiceMouthCount || said == 0) {
        frame = SdlVoiceRestFrame(commands, total, total);
    } else if (voiceMouthTimes[window + 1] == voiceMouthTimes[window]) {
        spoken = voiceMouthTimes[window];
        frame = SdlVoiceRestFrame(commands,
                                  spoken >= said ? total : (Uint32)((Uint64)spoken * total / said),
                                  total);
    } else {
        target = (Uint64)(voiceMouthTimes[window] * 441 + position % 441) * total /
                 (said * 441);
        frame = 0;
        for (i = 0; i < SDL_VOICE_SCRIPT_LIMIT && commands[i] >= 0; i += 2) {
            if (commands[i] >= SDL_VOICE_SMILE)
                continue;
            frame = commands[i];
            if (target < (Uint32)SDL_max(1, commands[i + 1]))
                break;
            target -= SDL_max(1, commands[i + 1]);
        }
    }
    SDL_UnlockAudioDevice(g_wAudioDevice);
    return frame;
}

/* WingLoader's recordings start with 8 bytes of file header, which click
 * when played (#33). Returns how many bytes to skip, or 0. */
static Uint32 SdlVoiceHeaderBytes(const Uint8 *data, Uint32 length, const SDL_AudioSpec *format)
{
    const int wide = format->format != AUDIO_U8;
    int value[8];
    int i;

    if (format->channels != 1 || length < (wide ? 32U : 16U))
        return 0;
    for (i = 0; i < 8; i++)
        value[i] = wide ? ((Sint16)(data[i * 2] | data[i * 2 + 1] << 8) + 128) >> 8 : data[i] - 128;
    if (value[0] != value[2] || value[1] != value[3] || (value[0] != 7 && value[0] != 9) ||
        value[1] < 79 || value[1] > 91 || value[7] != -1)
        return 0;
    return wide ? 16 : 8;
}

int SdlPlayVoiceWav(const char *path)
{
    SDL_AudioSpec format;
    SDL_AudioCVT conversion;
    SDL_RWops *file;
    Uint8 *source;
    Uint32 length, header;
    Uint32 *mouthTimes, windows, i, threshold, voiced = 0;
    Uint64 power = 0;
    Sint64 size;

    if (!g_wAudioDevice)
        return 0;
    file = SDL_RWFromFile(path, "rb");
    if (!file)
        return 0;
    size = SDL_RWsize(file);
    if (size < 44 || size > 32 * 1024 * 1024) {
        SDL_RWclose(file);
        return 0;
    }
    if (!SDL_LoadWAV_RW(file, 1, &format, &source, &length))
        return 0;
    if (!length || length > 32 * 1024 * 1024 ||
        format.freq < 4000 || format.freq > 96000 ||
        (format.channels != 1 && format.channels != 2) ||
        (format.format != AUDIO_U8 && format.format != AUDIO_S16LSB) ||
        SDL_BuildAudioCVT(&conversion, format.format, format.channels, format.freq,
                          AUDIO_S16SYS, 2, 22050) < 0 ||
        conversion.len_mult < 1 || length > (32 * 1024 * 1024) / conversion.len_mult) {
        SDL_FreeWAV(source);
        return 0;
    }
    header = SdlVoiceHeaderBytes(source, length, &format);
    conversion.len = (int)(length - header);
    conversion.buf = SDL_malloc(length * conversion.len_mult);
    if (!conversion.buf) {
        SDL_FreeWAV(source);
        return 0;
    }
    SDL_memcpy(conversion.buf, source + header, length - header);
    SDL_FreeWAV(source);
    if (SDL_ConvertAudio(&conversion) < 0) {
        SDL_free(conversion.buf);
        return 0;
    }
    {
        /* Fade each end in or out over about 3 ms: some recordings were cut
         * from longer ones and start or stop mid-waveform, a click too. */
        Sint16 *samples = (Sint16 *)conversion.buf;
        Uint32 frames = (Uint32)conversion.len_cvt / 4;
        Uint32 ramp = SDL_min(64U, frames / 2), k;

        for (k = 0; k < ramp; k++) {
            samples[k * 2] = (Sint16)(samples[k * 2] * (Sint32)k / (Sint32)ramp);
            samples[k * 2 + 1] = (Sint16)(samples[k * 2 + 1] * (Sint32)k / (Sint32)ramp);
            samples[(frames - 1 - k) * 2] = (Sint16)(samples[(frames - 1 - k) * 2] * (Sint32)k / (Sint32)ramp);
            samples[(frames - 1 - k) * 2 + 1] =
                (Sint16)(samples[(frames - 1 - k) * 2 + 1] * (Sint32)k / (Sint32)ramp);
        }
    }
    windows = ((Uint32)conversion.len_cvt / 4 + 440) / 441;
    mouthTimes = SDL_calloc(windows + 1, sizeof(*mouthTimes));
    if (!windows || !mouthTimes) {
        SDL_free(mouthTimes);
        SDL_free(conversion.buf);
        return 0;
    }
    for (i = 0; i < windows; i++) {
        Uint32 start = i * 882, end = SDL_min(start + 882, (Uint32)conversion.len_cvt / 2), j;
        const Sint16 *samples = (const Sint16 *)conversion.buf;
        Sint64 sum = 0;
        Uint64 squares = 0;
        for (j = start; j < end; j++) {
            sum += samples[j];
            squares += (Sint64)samples[j] * samples[j];
        }
        /* Remove DC offset so unsigned PCM silence does not animate a mouth. */
        mouthTimes[i] = (squares * (end - start) - sum * sum) /
                        ((Uint64)(end - start) * (end - start));
        power += mouthTimes[i];
    }
    threshold = SDL_max(128 * 128, power / windows / 64);
    for (i = 0; i < windows; i++) {
        Uint32 active = mouthTimes[i] > threshold;
        mouthTimes[i] = voiced;
        voiced += active;
    }
    mouthTimes[windows] = voiced;
    SDL_LockAudioDevice(g_wAudioDevice);
    SDL_free(voicePcm);
    SDL_free(voiceMouthTimes);
    voicePcm = conversion.buf;
    voiceMouthTimes = mouthTimes;
    voiceMouthCount = windows;
    voiceBytes = conversion.len_cvt;
    voicePosition = 0;
    voiceBufferStart = voiceBufferTick = 0;
    SDL_UnlockAudioDevice(g_wAudioDevice);
    return voiceBytes != 0;
}
