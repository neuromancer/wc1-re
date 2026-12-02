/* Super Wing Commander's 3DO release (threedo.c): Origin's packet archive
 * and 3DO cels. */
#ifndef SDL_PORT_THREEDO_H
#define SDL_PORT_THREEDO_H

#include "swc.h"

/* An IDIR archive: gamedat/gamedat holds packets, gamedat/soundbank AIFF and
 * AIFC files. */
typedef struct SwcIdirMember {
    char name[33];
    size_t offset;
    uint32_t size;
} SwcIdirMember;

typedef struct SwcIdir {
    SwcBuffer file;
    SwcIdirMember *members;
    size_t count;
} SwcIdir;

int SwcOpenIdir(const char *path, SwcIdir *idir);
void SwcCloseIdir(SwcIdir *idir);
const SwcIdirMember *SwcFindIdirMember(const SwcIdir *idir, const char *name);
/* Decodes a soundbank effect or instrument, AIFF or SDX2 AIFC. */
int SwcRead3doSound(const uint8_t *data, size_t size, SwcSound *sound);

/* Whether a file is the 3DO release's packet archive, gamedat/gamedat. */
int SwcIs3doArchive(const char *path);
int SwcOpen3doArchive(const char *path);
void SwcClose3doArchive(void);
int SwcUsing3doArchive(void);
/* Lists the archive's packets as the Mac CMF chunks made from them. */
int SwcOpen3doPackets(SwcCmf *cmf);
/* Copies a data packet, or decodes a cel packet into an ARGB frame set. */
int SwcGet3doChunk(const SwcChunkInfo *info, SwcBuffer *chunk);
/* The same for a member without a Mac chunk type, such as splash.cel. */
int SwcRead3doPacket(const char *member, uint32_t index, SwcBuffer *chunk);
/* A 3DO movie (movies/), read through SwcMovieOpen and SwcMovieNextFrame. */
int SwcOpen3doMovie(const char *path, SwcMovie *movie);
int SwcNext3doMovieFrame(SwcMovie *movie);

/* The 3DO music (threedo_music.c): play and stop run under the audio
 * device's lock, mixing on its callback. Unknown names stop the music. */
int SwcInit3doMusic(void);
void SwcFree3doMusic(void);
int SwcPlay3doMusic(const char *name, float gain);
void SwcStop3doMusic(void);
void SwcMix3doMusic(float *samples, int frames);

/* The engine's interface colours, by Mac palette index, from the 3DO's
 * text colours. */
void SwcGet3doUiColors(SDL_Color colors[256]);

#endif
