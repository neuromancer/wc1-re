/* Super Wing Commander's 3DO release (threedo.c): Origin's packet archive
 * and 3DO cels. */
#ifndef SDL_PORT_THREEDO_H
#define SDL_PORT_THREEDO_H

#include "swc.h"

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
/* Stand-ins for the Mac palettes' interface colours, by the engine's
 * palette indices, until the 3DO's own are read. */
void SwcGet3doUiColors(SDL_Color colors[256]);

#endif
