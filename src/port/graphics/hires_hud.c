/* Hi-res HUD text (issues #29 and #37): in flight, the enhanced renderer
 * shows cockpit text, nav labels and HUD messages at twice the resolution,
 * in Trov's double-resolution cockpit font (English, German, Spanish or
 * French) or FONTS.FNT's conversation font.
 *
 * The game still draws all its text at 320x200. DrawFontGlyph records each
 * letter as it draws it: the cell, the character, its colour and the cell's
 * pixels before and after. Letters drawn off screen (HUD messages in the
 * space buffer, the nav map's labels) follow the copy that puts them on the
 * screen. At each present, the letters the frame still shows are erased from
 * it and redrawn on a 640x400 layer, which gl_renderer.c draws over the
 * frame. A letter something covers stays hidden in its line for a while, and
 * the mouse cursor and the flight pointer are redrawn above the text. */
#include "wc1.h"

#include "video_internal.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Generated from third_party/double-resolution-cockpit-font (CC BY 4.0). */
extern const unsigned char abHiResCockpitFont[];
extern const unsigned char abHiResCockpitFontDe[];
extern const unsigned char abHiResCockpitFontEs[];
extern const unsigned char abHiResCockpitFontFr[];
extern const unsigned int nHiResCockpitFontSize;
extern const unsigned int nHiResCockpitFontDeSize;
extern const unsigned int nHiResCockpitFontEsSize;
extern const unsigned int nHiResCockpitFontFrSize;

#define HIRES_HUD_GLYPH_CAPACITY 1024
/* Text drawn off screen until it is copied: HUD messages in the space
   buffer and the nav map's labels. */
#define HIRES_HUD_OFFSCREEN_GLYPH_CAPACITY 512
#define HIRES_HUD_CELL_WIDTH 16
#define HIRES_HUD_CELL_HEIGHT 8
#define HIRES_HUD_TEXT_FONT 0
#define HIRES_HUD_COCKPIT_FONT 2
/* How many presents a hidden glyph whose whole line is gone is kept. */
#define HIRES_HUD_HIDDEN_FRAME_LIMIT 15

/* The cockpit fonts the double-resolution fonts redraw, by the size and
   SDL_crc32 of FONTS.FNT's section 2 as the game loads it: the original, the
   original with the Spanish or French catalog's glyphs (so a change to
   translations/<language>/glyphs.json changes these), and the German fan
   patch's. With any other, the conversation font stands in. */
static const struct {
    unsigned int size;
    Uint32 crc;
    const unsigned char *font;
    const unsigned int *fontSize;
} g_aHiResCockpitFonts[] = {
    {4342, 0xb2f668c0u, abHiResCockpitFont, &nHiResCockpitFontSize},
    {4474, 0x56d9aebcu, abHiResCockpitFontDe, &nHiResCockpitFontDeSize},
    {4612, 0x2d9aa4fau, abHiResCockpitFontEs, &nHiResCockpitFontEsSize},
    {4672, 0x229354b3u, abHiResCockpitFontFr, &nHiResCockpitFontFrSize},
};

typedef struct HiResGlyph {
    const unsigned char *buffer;
    unsigned short stride;
    short x;
    short y;
    unsigned char width;
    unsigned char height;
    unsigned char character;
    unsigned char colour;
    unsigned char background;
    unsigned char centered;
    /* 1 when the game drew the cell's first row elsewhere. */
    unsigned char skipped;
    /* Presents in a row that have not shown the letter. */
    unsigned char misses;
    /* The present when this letter first appeared at this place. */
    unsigned int stamp;
    unsigned char before[HIRES_HUD_CELL_WIDTH * HIRES_HUD_CELL_HEIGHT];
    unsigned char after[HIRES_HUD_CELL_WIDTH * HIRES_HUD_CELL_HEIGHT];
} HiResGlyph;

/* Recorded glyphs, in the order they were stored. A glyph being removed is
   marked with a width of 0 until SweepHiResGlyphs. */
typedef struct HiResGlyphList {
    HiResGlyph *glyphs;
    unsigned int count;
    unsigned int capacity;
} HiResGlyphList;

/* The layer gl_renderer.c draws: an index and a coverage byte per pixel. */
static unsigned char g_abHiResLayer[SDL_PORT_HIRES_WIDTH *
                                    SDL_PORT_HIRES_HEIGHT * 2];
static int g_bHiResLayerVisible;
static int g_bHiResLayerDirty;
/* The frame without the mouse cursor, which letters are checked against. */
static unsigned char g_abHiResCheckFrame[SDL_PORT_FRAME_WIDTH *
                                         SDL_PORT_FRAME_HEIGHT];
static int g_bHiResHudFonts;
static int g_nHiResHudFlightDepth;
static unsigned char *g_pHiResFont;
static size_t g_nHiResFontSize;
static int g_bHiResFontUnavailable;
/* The g_aHiResCockpitFonts entry for the game's cockpit font, -1 when it
   has none, -2 until checked. */
static int g_nHiResCockpitFont = -2;
static HiResGlyph g_aHiResGlyphs[HIRES_HUD_GLYPH_CAPACITY];
static HiResGlyph g_aHiResOffscreenGlyphs[HIRES_HUD_OFFSCREEN_GLYPH_CAPACITY];
/* The letters on the screen, and those drawn off screen. */
static HiResGlyphList g_stHiResGlyphs = {g_aHiResGlyphs, 0,
                                         HIRES_HUD_GLYPH_CAPACITY};
static HiResGlyphList g_stHiResOffscreenGlyphs = {
    g_aHiResOffscreenGlyphs, 0, HIRES_HUD_OFFSCREEN_GLYPH_CAPACITY};
static HiResGlyph g_stPendingHiResGlyph;
static int g_bHiResGlyphPending;
static unsigned int g_nHiResPresentCount;
/* The flight pointer the HUD drew into the space buffer this frame (#37):
   drawn until that buffer is copied, then shown until the present, with the
   pixels it covers there, their colours and the buffer's place on screen. */
static struct {
    unsigned char mask[SDL_PORT_FRAME_WIDTH * SDL_PORT_FRAME_HEIGHT];
    unsigned char colours[SDL_PORT_FRAME_WIDTH * SDL_PORT_FRAME_HEIGHT];
    const unsigned char *buffer;
    int offsetX;
    int offsetY;
    int drawn;
    int shown;
} g_stHiResPointer;

/* A copy of a FONTS.FNT section, loaded through the same patched and
   translated packet path as the game's fonts, or NULL. PacketLoad only fills
   buffers from the game's own allocator, so the packet is copied and let go,
   and the game's packet state is left as it was. */
static unsigned char *CopyFontPacket(short section, unsigned int *size)
{
    const char *filename;
    unsigned char *copy;
    unsigned char *packet;
    void *savedAllocation;
    short savedError;

    filename = pDiskFileRecords[0].name;
    savedError = nPacketError;
    savedAllocation = pLastPacketAllocation;
    copy = 0;
    *size = GetPacketSize(filename, section);
    if (*size >= 772 && *size <= 65535) {
        packet = PacketLoad(filename, section, 0, 0, 0);
        if (packet != 0) {
            copy = malloc(*size);
            if (copy != 0)
                memcpy(copy, packet, *size);
            ReleasePacketHandle(packet);
        }
    }
    pLastPacketAllocation = savedAllocation;
    nPacketError = savedError;
    return copy;
}

/* Keeps a private copy of the conversation font, so its lifetime does not
   depend on scene fonts. */
static int LoadHiResFont(void)
{
    unsigned int size;

    if (g_pHiResFont != 0)
        return 1;
    if (g_bHiResFontUnavailable || pDiskFileRecords == 0)
        return 0;
    g_pHiResFont = CopyFontPacket(HIRES_HUD_TEXT_FONT, &size);
    g_nHiResFontSize = size;
    g_bHiResFontUnavailable = g_pHiResFont == 0;
    return g_pHiResFont != 0;
}

/* The g_aHiResCockpitFonts entry that redraws the game's cockpit font,
   loaded as the game loads it with the selected catalog, or -1: another
   font's characters may not be the redrawn ones. */
static int FindHiResCockpitFont(void)
{
    unsigned char *font;
    unsigned int index;
    unsigned int size;

    if (g_nHiResCockpitFont == -2 && pDiskFileRecords != 0) {
        g_nHiResCockpitFont = -1;
        font = CopyFontPacket(HIRES_HUD_COCKPIT_FONT, &size);
        for (index = 0; font != 0 &&
             index < SDL_arraysize(g_aHiResCockpitFonts); index++) {
            if (size == g_aHiResCockpitFonts[index].size &&
                SDL_crc32(0, font, size) == g_aHiResCockpitFonts[index].crc)
                g_nHiResCockpitFont = (int)index;
        }
        free(font);
    }
    return g_nHiResCockpitFont >= 0 ? g_nHiResCockpitFont : -1;
}

/* The hi-res font for text the game draws in cells this many rows tall, or
   NULL: a double-resolution font for the cockpit font's 6-row cells, when
   one redraws it, and otherwise the conversation font. */
static const unsigned char *HiResFontFor(int cellHeight, size_t *size)
{
    int cockpitFont;

    cockpitFont = cellHeight == 6 ? FindHiResCockpitFont() : -1;
    if (cockpitFont >= 0) {
        *size = *g_aHiResCockpitFonts[cockpitFont].fontSize;
        return g_aHiResCockpitFonts[cockpitFont].font;
    }
    *size = 0;
    if (!LoadHiResFont())
        return 0;
    *size = g_nHiResFontSize;
    return g_pHiResFont;
}

static void ForgetHiResGlyphs(void)
{
    g_stHiResGlyphs.count = 0;
    g_stHiResOffscreenGlyphs.count = 0;
    g_bHiResGlyphPending = 0;
}

/* A catalog change must discard both the cached font and recorded glyphs.
   Keep the player's option, so the next draw loads the newly selected font. */
void SdlResetHiResHudFont(void)
{
    free(g_pHiResFont);
    g_pHiResFont = 0;
    g_nHiResFontSize = 0;
    g_bHiResFontUnavailable = 0;
    g_nHiResCockpitFont = -2;
    ForgetHiResGlyphs();
    g_bHiResLayerVisible = 0;
}

/* A hi-res font's bitmap of a character, or NULL when it has none. */
static const unsigned char *FindHiResGlyph(const unsigned char *data,
                                           size_t size,
                                           unsigned char character,
                                           int *width, int *height)
{
    size_t offset;
    size_t pixel;

    if (data == 0)
        return 0;
    *width = data[4 + character];
    *height = data[0] | (data[1] << 8);
    offset = (size_t)data[0x104 + character] |
             ((size_t)data[0x204 + character] << 8);
    if (*width == 0 || *height <= 0 || offset < 772 ||
        offset + (size_t)*width * (size_t)*height > size)
        return 0;
    /* Unused code-page slots can have a width and a valid offset but no
       ink. Keep the game's glyph instead of covering it with a blank one.
       Spaces intentionally have no ink. */
    if (character == ' ' || character == 0xa0)
        return data + offset;
    for (pixel = 0; pixel < (size_t)*width * (size_t)*height; pixel++) {
        if (data[offset + pixel] != 0xff && data[offset + pixel] != data[3])
            return data + offset;
    }
    return 0;
}

void SdlSetHiResHudFonts(int enabled)
{
    g_bHiResHudFonts = enabled != 0;
    if (!g_bHiResHudFonts)
        ForgetHiResGlyphs();
}

/* Marks the flight session, which GameFlow widens to the launch and the
   simulator's screens. Sessions nest. */
void SdlBeginHiResHudFlight(void)
{
    g_nHiResHudFlightDepth++;
}

void SdlEndHiResHudFlight(void)
{
    if (g_nHiResHudFlightDepth > 0)
        g_nHiResHudFlightDepth--;
    if (g_nHiResHudFlightDepth == 0) {
        ForgetHiResGlyphs();
        g_stHiResPointer.drawn = 0;
        g_stHiResPointer.shown = 0;
    }
}

static int SdlHiResHudFontsActive(void)
{
    /* The FM Towns release draws its own Japanese text. */
    return g_bHiResHudFonts && g_nHiResHudFlightDepth > 0 &&
        SdlGlOverlayReady() && !SdlUsingTownsData();
}

/* The list that records the text drawn into a buffer. */
static HiResGlyphList *HiResGlyphsIn(const unsigned char *buffer)
{
    return buffer == stScreenView.pixels ? &g_stHiResGlyphs
                                         : &g_stHiResOffscreenGlyphs;
}

/* Removes the glyphs marked with a width of 0, keeping the others' order. */
static void SweepHiResGlyphs(HiResGlyphList *list)
{
    unsigned int index;
    unsigned int kept;

    kept = 0;
    for (index = 0; index < list->count; index++) {
        if (list->glyphs[index].width == 0)
            continue;
        if (kept != index)
            list->glyphs[kept] = list->glyphs[index];
        kept++;
    }
    list->count = kept;
}

/* Called by DrawFontGlyph before drawing a HUD-font character: records the
   cell. Off-screen text keeps its buffer's coordinates until copied. */
int SdlBeginHiResGlyph(const Viewport *view, int cursorX, int y, int width,
                       int height, unsigned char character,
                       unsigned char colour, unsigned char background,
                       int centered)
{
    HiResGlyphList *list;
    HiResGlyph *glyph;
    const HiResGlyph *previous;
    const unsigned char *screen;
    const unsigned char *font;
    size_t fontSize;
    unsigned int index;
    long offset;
    long stride;
    int hiResWidth;
    int hiResHeight;
    int skipped;
    int pixel;
    int row;

    g_bHiResGlyphPending = 0;
    screen = stScreenView.pixels;
    if (!SdlHiResHudFontsActive() || view == 0 || view->pixels == 0 ||
        view->rowOffsets == 0 || screen == 0 || width <= 0 ||
        height < 2 || width > HIRES_HUD_CELL_WIDTH ||
        height > HIRES_HUD_CELL_HEIGHT || y < 0 || y < view->top ||
        y + height - 1 > view->bottom)
        return 0;
    if (height != 6) {
        /* Only HUD messages and the simulator's score lines; other 8-pixel
           text keeps the game's font. */
        if (height != 8 || background != 0xff ||
            view->pixels != stSpaceBufferViewport.pixels ||
            (view != &stSpaceBufferViewport &&
             (!centered || view->bottom - view->top != 60 ||
              view->left + view->right != 319)))
            return 0;
        /* SetHudTextColour erases a message by drawing it again in the
           space clear colour. Those glyphs are not text. */
        if (colour == cPrimaryViewBufferColour) {
            list = &g_stHiResOffscreenGlyphs;
            for (index = 0; index < list->count; index++) {
                if (list->glyphs[index].height == 8)
                    list->glyphs[index].width = 0;
            }
            SweepHiResGlyphs(list);
            return 0;
        }
    }
    font = HiResFontFor(height, &fontSize);
    if (FindHiResGlyph(font, fontSize, character, &hiResWidth,
                       &hiResHeight) == 0)
        return 0;
    /* Past buffer offset 0x8000 DrawFontGlyph wraps the first row, which is
       blank in this font; keep the cell with the rest of the letter. */
    skipped = view->top == y && (view->rowOffsets[y] & 0x8000) != 0;
    offset = (long)view->rowOffsets[y] + cursorX;
    stride = (long)view->rowOffsets[y + 1] - view->rowOffsets[y];
    if (view->pixels == screen && stride != SDL_PORT_FRAME_WIDTH)
        return 0;
    if (offset < 0 || stride < width || stride > 0xffff ||
        offset % stride + width > stride ||
        (view->pixels == screen &&
         offset / stride + height > SDL_PORT_FRAME_HEIGHT))
        return 0;
    for (row = 1; row < height; row++) {
        if ((long)view->rowOffsets[y + row] + cursorX !=
            offset + (long)row * stride)
            return 0;
    }
    glyph = &g_stPendingHiResGlyph;
    glyph->buffer = view->pixels;
    glyph->stride = (unsigned short)stride;
    glyph->x = (short)(offset % stride);
    glyph->y = (short)(offset / stride);
    glyph->width = (unsigned char)width;
    glyph->height = (unsigned char)height;
    glyph->character = character;
    glyph->colour = colour;
    glyph->background = background;
    glyph->centered = centered != 0;
    glyph->skipped = (unsigned char)skipped;
    glyph->misses = 0;
    for (row = 0; row < height; row++)
        memcpy(glyph->before + row * width,
               view->pixels + offset + (long)row * stride, (size_t)width);
    /* Transparent text redrawn over itself would record its old letter as
       background; reuse the clean background under surviving ink. */
    if (background == 0xff) {
        list = HiResGlyphsIn(glyph->buffer);
        for (index = 0; index < list->count; index++) {
            previous = &list->glyphs[index];
            if (previous->buffer != glyph->buffer ||
                previous->stride != glyph->stride ||
                previous->x != glyph->x || previous->y != glyph->y ||
                previous->width != width || previous->height != height ||
                previous->character != character ||
                previous->background != 0xff)
                continue;
            for (pixel = 0; pixel < width * height; pixel++) {
                if (previous->after[pixel] != previous->before[pixel] &&
                    glyph->before[pixel] == previous->after[pixel])
                    glyph->before[pixel] = previous->before[pixel];
            }
            break;
        }
    }
    g_bHiResGlyphPending = 1;
    return 1;
}

/* Text cells do not overlap, so a glyph drawn over part of a recorded one's
   cell replaces it. A full list starts over. */
static void StoreHiResGlyph(HiResGlyphList *list, const HiResGlyph *glyph)
{
    HiResGlyph *other;
    unsigned int index;
    unsigned int slot;
    unsigned int stamp;

    slot = list->count;
    stamp = g_nHiResPresentCount;
    for (index = 0; index < list->count; index++) {
        other = &list->glyphs[index];
        if (other->buffer != glyph->buffer ||
            other->x >= glyph->x + glyph->width ||
            glyph->x >= other->x + other->width ||
            other->y >= glyph->y + glyph->height ||
            glyph->y >= other->y + other->height)
            continue;
        if (slot == list->count) {
            slot = index;
            /* The same letter drawn again keeps its age. */
            if (other->x == glyph->x && other->y == glyph->y &&
                other->width == glyph->width &&
                other->height == glyph->height &&
                other->character == glyph->character)
                stamp = other->stamp;
        } else {
            other->width = 0;
        }
    }
    if (slot == list->count) {
        if (list->count == list->capacity)
            list->count = slot = 0;
        list->count++;
    }
    list->glyphs[slot] = *glyph;
    list->glyphs[slot].stamp = stamp;
    SweepHiResGlyphs(list);
}

/* The pixel the cell had at this pixel before the letter was drawn. */
static unsigned char HiResGlyphBackground(const HiResGlyph *glyph, int pixel)
{
    return glyph->background != 0xff ? glyph->background
                                     : glyph->before[pixel];
}

/* Whether the game's glyph drew its letter at this pixel of its cell. */
static int HiResGlyphInk(const HiResGlyph *glyph, int pixel)
{
    if (pixel < glyph->skipped * glyph->width)
        return 0;
    return glyph->after[pixel] != HiResGlyphBackground(glyph, pixel);
}

static int HiResGlyphHasInk(const HiResGlyph *glyph)
{
    int pixel;

    for (pixel = 0; pixel < glyph->width * glyph->height; pixel++) {
        if (HiResGlyphInk(glyph, pixel))
            return 1;
    }
    return 0;
}

/* The HUD drew the flight pointer into the space buffer. Its pixels are
   noted when that buffer is copied, so the letters under it keep matching
   and it is drawn back above the text (#37). */
void SdlNoteHiResFlightPointer(void)
{
    g_stHiResPointer.drawn = 1;
}

/* Whether the flight pointer covers pixel (x, y) of the space buffer, or of
   the screen. */
static int HiResPointerCovers(int x, int y, int screen)
{
    if (!g_stHiResPointer.shown)
        return 0;
    if (screen) {
        x -= g_stHiResPointer.offsetX;
        y -= g_stHiResPointer.offsetY;
    }
    if (x < 0 || y < 0 || x >= SDL_PORT_FRAME_WIDTH ||
        y >= SDL_PORT_FRAME_HEIGHT)
        return 0;
    return g_stHiResPointer.mask[y * SDL_PORT_FRAME_WIDTH + x] != 0;
}

/* Whether a buffer still shows the game's letter in the glyph's cell: its
   ink, a few pixels of which may have turned back to background (#37), less
   those under the flight pointer (1: in the space buffer, 2: on the
   screen). */
static int HiResGlyphMatches(const HiResGlyph *glyph,
                             const unsigned char *pixels, long stride,
                             int pointer)
{
    const unsigned char *cell;
    int column;
    int erased;
    int ink;
    int pixel;
    int row;

    erased = 0;
    ink = 0;
    for (row = glyph->skipped; row < glyph->height; row++) {
        cell = pixels + (long)(glyph->y + row) * stride + glyph->x;
        for (column = 0; column < glyph->width; column++) {
            pixel = row * glyph->width + column;
            if (!HiResGlyphInk(glyph, pixel) ||
                (pointer != 0 &&
                 HiResPointerCovers(glyph->x + column, glyph->y + row,
                                    pointer == 2)))
                continue;
            ink++;
            if (cell[column] == glyph->after[pixel])
                continue;
            if (cell[column] != HiResGlyphBackground(glyph, pixel))
                return 0;
            erased++;
        }
    }
    return erased * 3 <= ink;
}

/* Buffers, then rows top to bottom and left to right, so a line's glyphs
   are adjacent. */
static int CompareHiResGlyphs(const void *left, const void *right)
{
    const HiResGlyph *first = (const HiResGlyph *)left;
    const HiResGlyph *second = (const HiResGlyph *)right;

    if (first->buffer != second->buffer)
        return (uintptr_t)first->buffer < (uintptr_t)second->buffer ? -1 : 1;
    if (first->y != second->y)
        return first->y - second->y;
    return first->x - second->x;
}

/* Whether the second glyph continues the first's run of text. */
static int HiResGlyphsAdjacent(const HiResGlyph *first,
                               const HiResGlyph *second)
{
    return second->buffer == first->buffer && second->y == first->y &&
        second->height == first->height &&
        second->x == first->x + first->width;
}

/* The end of the run of adjacent glyphs that starts at first. */
static unsigned int HiResRunEnd(const HiResGlyphList *list,
                                unsigned int first)
{
    unsigned int last;

    last = first + 1;
    while (last < list->count &&
           HiResGlyphsAdjacent(&list->glyphs[last - 1], &list->glyphs[last]))
        last++;
    return last;
}

/* Sorts the glyphs into runs of adjacent cells and drops the runs without a
   letter: a space only stays with the text it separates. */
static void DropHiResSpaceRuns(HiResGlyphList *list)
{
    unsigned int first;
    unsigned int last;
    unsigned int index;
    int ink;

    qsort(list->glyphs, list->count, sizeof(list->glyphs[0]),
          CompareHiResGlyphs);
    for (first = 0; first < list->count; first = last) {
        last = HiResRunEnd(list, first);
        ink = 0;
        for (index = first; index < last; index++)
            ink |= HiResGlyphHasInk(&list->glyphs[index]);
        if (ink)
            continue;
        for (index = first; index < last; index++)
            list->glyphs[index].width = 0;
    }
    SweepHiResGlyphs(list);
}

/* After the game drew the glyph: keep the cell's new pixels and replace any
   earlier glyph recorded at the same place. */
void SdlEndHiResGlyph(void)
{
    HiResGlyph *glyph;
    const unsigned char *cell;
    int row;

    if (!g_bHiResGlyphPending)
        return;
    g_bHiResGlyphPending = 0;
    glyph = &g_stPendingHiResGlyph;
    cell = glyph->buffer + (long)glyph->y * glyph->stride + glyph->x;
    for (row = 0; row < glyph->height; row++)
        memcpy(glyph->after + row * glyph->width,
               cell + (long)row * glyph->stride, glyph->width);
    StoreHiResGlyph(HiResGlyphsIn(glyph->buffer), glyph);
}

/* Whether a glyph lies in the copied rectangle of the source buffer. */
static int HiResGlyphInside(const HiResGlyph *glyph, const Viewport *source,
                            long stride, int left, int top, int right,
                            int bottom)
{
    return glyph->buffer == source->pixels && glyph->stride == stride &&
        glyph->x >= left && glyph->y >= top &&
        glyph->x + glyph->width - 1 <= right &&
        glyph->y + glyph->height - 1 <= bottom;
}

/* After a buffer is copied to the screen, its glyphs in the copied area
   move with it; those it no longer shows follow it hidden (#37). */
static void CopyHiResGlyphsToScreen(const Viewport *source, int left, int top,
                                    int right, int bottom, int offsetX,
                                    int offsetY)
{
    HiResGlyphList *list;
    HiResGlyph copied;
    HiResGlyph *glyph;
    long stride;
    unsigned int index;
    int pointer;
    int x;
    int y;

    list = &g_stHiResOffscreenGlyphs;
    if (!SdlHiResHudFontsActive() || source == 0 ||
        stScreenView.pixels == 0 || source->pixels == 0 ||
        source->pixels == stScreenView.pixels || source->rowOffsets == 0 ||
        source->top < 0 || source->top >= source->bottom || list->count == 0)
        return;
    stride = (long)source->rowOffsets[source->top + 1] -
             source->rowOffsets[source->top];
    pointer = g_stHiResPointer.shown &&
        source->pixels == g_stHiResPointer.buffer;
    for (index = 0; index < list->count; index++) {
        glyph = &list->glyphs[index];
        if (!HiResGlyphInside(glyph, source, stride, left, top, right, bottom))
            continue;
        if (HiResGlyphMatches(glyph, source->pixels, stride, pointer))
            glyph->misses = 0;
        else if (++glyph->misses > HIRES_HUD_HIDDEN_FRAME_LIMIT)
            glyph->width = 0;
    }
    SweepHiResGlyphs(list);
    DropHiResSpaceRuns(list);
    for (index = 0; index < list->count; index++) {
        glyph = &list->glyphs[index];
        x = glyph->x + offsetX;
        y = glyph->y + offsetY;
        if (!HiResGlyphInside(glyph, source, stride, left, top, right,
                              bottom) ||
            x < 0 || y < 0 || x + glyph->width > SDL_PORT_FRAME_WIDTH ||
            y + glyph->height > SDL_PORT_FRAME_HEIGHT)
            continue;
        copied = *glyph;
        copied.buffer = stScreenView.pixels;
        copied.stride = SDL_PORT_FRAME_WIDTH;
        copied.x = (short)x;
        copied.y = (short)y;
        StoreHiResGlyph(&g_stHiResGlyphs, &copied);
    }
}

/* CopyViewportContents puts the source's corner on the destination's. */
void SdlCopyHiResGlyphs(const Viewport *source, const Viewport *destination)
{
    if (source == 0 || destination == 0 ||
        destination->pixels != stScreenView.pixels)
        return;
    CopyHiResGlyphsToScreen(source, source->left, source->top, source->right,
                            source->bottom, destination->left - source->left,
                            destination->top - source->top);
}

/* Marks in mask, laid out as the screen, the pixels of the cursor shape
   drawn at (x, y) in view: those RestoreSpriteBackground puts back. */
static void MarkCursorPixels(unsigned char *mask, const Viewport *view,
                             short x, short y)
{
    unsigned char coverage[sizeof(abCursorSaveArea)];
    Viewport viewport;

    memset(mask, 0, SDL_PORT_FRAME_WIDTH * SDL_PORT_FRAME_HEIGHT);
    memset(coverage, 0xff, sizeof(coverage));
    viewport = *view;
    viewport.pixels = mask;
    viewport.allocation = mask;
    RestoreSpriteBackground(&viewport, coverage, x, y,
                            stMouseCursorState.shape,
                            stMouseCursorState.frame);
}

/* Where the flight pointer the HUD drew this frame covers the space buffer
   being copied. Only for a buffer laid out as the screen is. */
static void NoteHiResFlightPointer(const Viewport *source, int originX,
                                   int originY)
{
    g_stHiResPointer.shown = 0;
    if (!g_stHiResPointer.drawn)
        return;
    g_stHiResPointer.drawn = 0;
    if (!SdlHiResHudFontsActive() || stMouseCursorState.viewport == 0 ||
        stMouseCursorState.shape == 0 ||
        stMouseCursorState.viewport->pixels != source->pixels ||
        source->rowOffsets == 0 || source->top < 0 ||
        source->top >= source->bottom ||
        source->bottom >= SDL_PORT_FRAME_HEIGHT ||
        source->rowOffsets[source->top] !=
            (long)source->top * SDL_PORT_FRAME_WIDTH ||
        source->rowOffsets[source->top + 1] !=
            (long)(source->top + 1) * SDL_PORT_FRAME_WIDTH ||
        source->rowOffsets[source->bottom] !=
            (long)source->bottom * SDL_PORT_FRAME_WIDTH)
        return;
    MarkCursorPixels(g_stHiResPointer.mask, source,
                     (short)nStoredMouseCursorPosX, (short)nSavedMouseCursorY);
    memcpy(g_stHiResPointer.colours, source->pixels,
           (size_t)(source->bottom + 1) * SDL_PORT_FRAME_WIDTH);
    g_stHiResPointer.buffer = source->pixels;
    g_stHiResPointer.offsetX = originX;
    g_stHiResPointer.offsetY = originY;
    g_stHiResPointer.shown = 1;
}

/* BlitViewportScanlineRuns copies the space buffer's view window, shifted
   by the geometry's origin. Text it leaves under the cockpit no longer
   matches the presented frame and is dropped there. */
void SdlCopyHiResGlyphRuns(const Viewport *source, const Viewport *destination,
                           int originX, int originY)
{
    if (source == 0 || destination == 0 ||
        destination->pixels != stScreenView.pixels)
        return;
    NoteHiResFlightPointer(source, originX, originY);
    CopyHiResGlyphsToScreen(source, 0, 0, 0x7fff, 0x7fff, originX, originY);
}

/* The hi-res font keeps its letter spacing in each glyph's leading columns. */
static int HiResLeadingBlank(const unsigned char *bitmap, int width,
                             int height, unsigned char background)
{
    int column;
    int row;
    unsigned char value;

    for (column = 0; column < width; column++) {
        for (row = 0; row < height; row++) {
            value = bitmap[row * width + column];
            if (value != 0xff && value != background)
                return column;
        }
    }
    return width;
}

static void SetHiResPixel(int x, int y, unsigned char index)
{
    unsigned char *pixel;

    if (x < 0 || y < 0 || x >= SDL_PORT_HIRES_WIDTH ||
        y >= SDL_PORT_HIRES_HEIGHT)
        return;
    pixel = g_abHiResLayer + ((size_t)y * SDL_PORT_HIRES_WIDTH + x) * 2;
    pixel[0] = index;
    pixel[1] = 0xff;
}

/* Draws the cursor pixels a mask marks above the text, each shifted by
   (offsetX, offsetY) onto the frame and doubled in its colour there. Given
   the cursor's colours, only where the frame still shows them. */
static void CompositeHiResCursor(const unsigned char *pixels,
                                 const unsigned char *mask,
                                 const unsigned char *colours, int offsetX,
                                 int offsetY)
{
    unsigned char colour;
    int column;
    int row;
    int x;
    int y;
    int screenX;
    int screenY;

    for (y = 0; y < SDL_PORT_FRAME_HEIGHT; y++) {
        for (x = 0; x < SDL_PORT_FRAME_WIDTH; x++) {
            if (mask[y * SDL_PORT_FRAME_WIDTH + x] == 0)
                continue;
            screenX = x + offsetX;
            screenY = y + offsetY;
            if (screenX < 0 || screenY < 0 ||
                screenX >= SDL_PORT_FRAME_WIDTH ||
                screenY >= SDL_PORT_FRAME_HEIGHT)
                continue;
            colour = pixels[screenY * SDL_PORT_FRAME_WIDTH + screenX];
            if (colours != 0 && colour != colours[y * SDL_PORT_FRAME_WIDTH + x])
                continue;
            for (row = 0; row < SDL_PORT_HIRES_SCALE; row++) {
                for (column = 0; column < SDL_PORT_HIRES_SCALE; column++)
                    SetHiResPixel(screenX * SDL_PORT_HIRES_SCALE + column,
                                  screenY * SDL_PORT_HIRES_SCALE + row,
                                  colour);
            }
        }
    }
}

/* A covered letter stays hidden in its line until newer text is drawn
   there or the line has been gone for a while. */
static void DropHiddenHiResGlyphs(HiResGlyphList *list)
{
    HiResGlyph *glyph;
    unsigned int first;
    unsigned int last;
    unsigned int index;
    unsigned int newest;
    int shown;

    for (first = 0; first < list->count; first = last) {
        last = HiResRunEnd(list, first);
        shown = 0;
        newest = 0;
        for (index = first; index < last; index++) {
            glyph = &list->glyphs[index];
            if (glyph->misses == 0) {
                shown = 1;
                if (glyph->stamp > newest)
                    newest = glyph->stamp;
            }
        }
        for (index = first; index < last; index++) {
            glyph = &list->glyphs[index];
            if (glyph->misses != 0 &&
                (shown ? glyph->stamp < newest
                       : glyph->misses > HIRES_HUD_HIDDEN_FRAME_LIMIT))
                glyph->width = 0;
        }
    }
    SweepHiResGlyphs(list);
}

/* Checks each recorded glyph against the frame: one it shows is kept, one it
   no longer shows counts another miss. */
static void CheckHiResGlyphs(HiResGlyphList *list)
{
    HiResGlyph *glyph;
    unsigned int index;

    for (index = 0; index < list->count; index++) {
        glyph = &list->glyphs[index];
        if (HiResGlyphMatches(glyph, g_abHiResCheckFrame,
                              SDL_PORT_FRAME_WIDTH, 2))
            glyph->misses = 0;
        else if (glyph->misses < 0xff)
            glyph->misses++;
    }
}

/* Erases the shown glyphs' letters from the frame the renderer presents. */
static void EraseShownHiResGlyphs(const HiResGlyphList *list,
                                  unsigned char *frame)
{
    const HiResGlyph *glyph;
    unsigned int index;
    int row;
    int column;
    int pixel;

    for (index = 0; index < list->count; index++) {
        glyph = &list->glyphs[index];
        if (glyph->misses != 0)
            continue;
        for (row = 0; row < glyph->height; row++) {
            for (column = 0; column < glyph->width; column++) {
                pixel = row * glyph->width + column;
                if (HiResGlyphInk(glyph, pixel))
                    frame[(glyph->y + row) * SDL_PORT_FRAME_WIDTH + glyph->x +
                          column] = HiResGlyphBackground(glyph, pixel);
            }
        }
    }
}

/* Draws a glyph's bitmap in a hi-res font on the layer, its left edge at
   left and its ink in the colour the game drew it in. A font shorter than
   twice the cell is centred in it. A hidden glyph keeps its place undrawn. */
static void DrawHiResGlyph(const HiResGlyph *glyph, const unsigned char *font,
                           const unsigned char *bitmap, int width, int height,
                           int left)
{
    unsigned char value;
    int row;
    int column;
    int top;

    if (glyph->misses != 0)
        return;
    top = glyph->y * SDL_PORT_HIRES_SCALE;
    if (height < glyph->height * SDL_PORT_HIRES_SCALE)
        top += (glyph->height * SDL_PORT_HIRES_SCALE - height) / 2;
    for (row = 0; row < height; row++) {
        for (column = 0; column < width; column++) {
            value = bitmap[row * width + column];
            if (value == 0xff || value == font[3])
                continue;
            SetHiResPixel(left + column, top + row,
                          value == font[2] ? glyph->colour : value);
        }
    }
}

/* Draws a run of count adjacent glyphs on the layer. A font twice the
   cells' height redraws each letter at twice its cell's size, so each glyph
   takes its cell's place; another font keeps its own spacing across the
   run. */
static void DrawHiResRun(const HiResGlyph *run, unsigned int count)
{
    const HiResGlyph *glyph;
    const unsigned char *bitmap;
    const unsigned char *font;
    size_t fontSize;
    unsigned int index;
    unsigned char fontBackground;
    int width;
    int height;
    int left;
    int total;
    int overflow;
    int lead;

    /* A run's cells share their height, and so their font. */
    font = HiResFontFor(run[0].height, &fontSize);
    if (font == 0)
        return;
    if ((font[0] | (font[1] << 8)) == run[0].height * SDL_PORT_HIRES_SCALE) {
        for (index = 0; index < count; index++) {
            glyph = &run[index];
            bitmap = FindHiResGlyph(font, fontSize, glyph->character, &width,
                                    &height);
            if (bitmap != 0)
                DrawHiResGlyph(glyph, font, bitmap, width, height,
                               glyph->x * SDL_PORT_HIRES_SCALE);
        }
        return;
    }
    fontBackground = font[3];
    total = 0;
    for (index = 0; index < count; index++) {
        if (FindHiResGlyph(font, fontSize, run[index].character, &width,
                           &height) != 0)
            total += width;
    }
    left = run[0].x * SDL_PORT_HIRES_SCALE;
    overflow = total - ((run[count - 1].x + run[count - 1].width) *
                            SDL_PORT_HIRES_SCALE - left);
    if (run[0].centered) {
        left -= overflow / 2;
        overflow = 0;
    } else if (overflow > 0) {
        bitmap = FindHiResGlyph(font, fontSize, run[0].character, &width,
                                &height);
        lead = bitmap != 0
            ? HiResLeadingBlank(bitmap, width, height, fontBackground)
            : 0;
        if (lead > overflow)
            lead = overflow;
        left -= lead;
        overflow -= lead;
    }
    for (index = 0; index < count; index++) {
        glyph = &run[index];
        bitmap = FindHiResGlyph(font, fontSize, glyph->character, &width,
                                &height);
        if (bitmap == 0)
            continue;
        if (overflow > 0 && index > 0 &&
            HiResLeadingBlank(bitmap, width, height, fontBackground) >= 2) {
            left--;
            overflow--;
        }
        DrawHiResGlyph(glyph, font, bitmap, width, height, left);
        left += width;
    }
}

/* Drops or hides the glyphs the frame no longer shows, erases the shown
   ones from the frame and draws them on the layer, run by run, under the
   mouse cursor and the flight pointer. */
void SdlBuildHiResHudLayer(const unsigned char *pixels, unsigned char *frame)
{
    HiResGlyphList *list;
    unsigned int first;
    unsigned int last;

    list = &g_stHiResGlyphs;
    g_bHiResLayerVisible = 0;
    if (!SdlHiResHudFontsActive()) {
        ForgetHiResGlyphs();
        g_stHiResPointer.shown = 0;
        return;
    }
    g_nHiResPresentCount++;
    SdlCopyFrameWithoutMouse(g_abHiResCheckFrame, pixels);
    CheckHiResGlyphs(list);
    DropHiResSpaceRuns(list);
    DropHiddenHiResGlyphs(list);
    if (list->count != 0) {
        memset(g_abHiResLayer, 0, sizeof(g_abHiResLayer));
        EraseShownHiResGlyphs(list, frame);
        for (first = 0; first < list->count; first = last) {
            last = HiResRunEnd(list, first);
            DrawHiResRun(&list->glyphs[first], last - first);
        }
        /* Letter checking is done with the check frame: it can hold the
           mouse cursor's mask. */
        if (bEventMouseCursorDrawnFlag != 0 &&
            stMouseCursorState.viewport != 0 &&
            stMouseCursorState.shape != 0 &&
            stMouseCursorState.viewport->pixels == pixels) {
            MarkCursorPixels(g_abHiResCheckFrame, stMouseCursorState.viewport,
                             (short)nMousePointerDrawnX,
                             (short)nMousePointerDrawnY);
            CompositeHiResCursor(pixels, g_abHiResCheckFrame, 0, 0, 0);
        }
        if (g_stHiResPointer.shown)
            CompositeHiResCursor(pixels, g_stHiResPointer.mask,
                                 g_stHiResPointer.colours,
                                 g_stHiResPointer.offsetX,
                                 g_stHiResPointer.offsetY);
        g_bHiResLayerVisible = 1;
        g_bHiResLayerDirty = 1;
    }
    g_stHiResPointer.shown = 0;
}

/* The layer to draw over this frame, or NULL when it has none; *changed is 1
   when it changed since it was last taken. */
const unsigned char *SdlTakeHiResHudLayer(int *changed)
{
    if (!g_bHiResLayerVisible)
        return 0;
    *changed = g_bHiResLayerDirty;
    g_bHiResLayerDirty = 0;
    return g_abHiResLayer;
}
