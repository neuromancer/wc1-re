/* Screenshots: the picture as presented goes to a PNG in the screenshots
 * folder, named as ScummVM names its own, and a line
 * says so for two seconds: in WC1's 8-row font, drawn on a copy of the frame,
 * or as one of SWC's notices (swc_options.c). The renderers save the picture
 * before drawing that line, so neither the game nor any screenshot sees it.
 * The co-op session's wait note is drawn the same way, a third of the way
 * down: in flight, over the view. */
#include "wc1.h"

#include "video_internal.h"
#include "sdl2-re/png.h"
#include "graphics/screenshot.h"
#include "sdl2-re/folders.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SDL_PORT_SCREENSHOT_MESSAGE_TICKS 2000
#define SDL_PORT_SCREENSHOT_LIMIT 100000

#ifdef _WIN32
#define SDL_PORT_PATH_SEPARATOR "\\"
#else
#define SDL_PORT_PATH_SEPARATOR "/"
#endif

static int g_bScreenshotRequested;
static char g_szScreenshotMessage[64];
static Uint32 g_dwScreenshotMessageEnd;
/* Whether the frame last shown carried the message. */
static int g_bScreenshotMessageShown;
static char g_szWaitNote[64];
/* The wait note the frame last shown carried. */
static char g_szWaitNoteShown[64];
static unsigned char g_abScreenshotFrame[SDL_PORT_FRAME_WIDTH *
                                         SDL_PORT_FRAME_HEIGHT];

void SdlRequestScreenshot(void)
{
    g_bScreenshotRequested = 1;
}

int SdlScreenshotRequested(void)
{
    return g_bScreenshotRequested;
}

static int ScreenshotFileExists(const char *path)
{
    SDL_RWops *file;

    file = SDL_RWFromFile(path, "rb");
    if (file == 0)
        return 0;
    SDL_RWclose(file);
    return 1;
}

const char *SdlSaveScreenshot(const unsigned char *pixels, int width,
                              int height, int bottomUp)
{
    char folder[1024];
    char path[1200];
    char name[32];
    int number;
    ptrdiff_t stride = (ptrdiff_t)width * 3;

    g_bScreenshotRequested = 0;
    SdlGetScreenshotFolder("Wing Commander Screenshots", folder, sizeof(folder));
    /* The first free number, as ScummVM takes it, after the game's name. */
    for (number = 1; number < SDL_PORT_SCREENSHOT_LIMIT; number++) {
        SDL_snprintf(name, sizeof(name), "%s-%05d.png",
                     SdlSwcFlightActive() ? "swc" : "wc1", number);
        SDL_snprintf(path, sizeof(path), "%s%s%s", folder,
                     folder[0] != 0 ? SDL_PORT_PATH_SEPARATOR : "", name);
        if (!ScreenshotFileExists(path))
            break;
    }
    if (bottomUp && pixels != NULL && height > 0) {
        pixels += stride * (height - 1);
        stride = -stride;
    }
    if (number < SDL_PORT_SCREENSHOT_LIMIT &&
        SdlWritePng(path, pixels, width, height, 3, stride)) {
        SDL_snprintf(g_szScreenshotMessage, sizeof(g_szScreenshotMessage),
                     "Saved screenshot '%s'", name);
        fprintf(stderr, "Saved screenshot %s\n", path);
    } else {
        SDL_snprintf(g_szScreenshotMessage, sizeof(g_szScreenshotMessage),
                     "Could not save screenshot");
        fprintf(stderr, "Could not save screenshot %s\n", path);
    }
    g_dwScreenshotMessageEnd =
        SDL_GetTicks() + SDL_PORT_SCREENSHOT_MESSAGE_TICKS;
    return g_szScreenshotMessage;
}

const char *SdlSaveRendererScreenshot(SDL_Renderer *renderer,
                                      const SDL_Rect *area)
{
    const char *message;
    unsigned char *pixels;
    SDL_Rect viewport;
    float scaleX;
    float scaleY;

    if (area == 0) {
        /* SDL reports the viewport in drawing units, which a logical size
           scales; at scale 1 they are output pixels. */
        SDL_RenderGetScale(renderer, &scaleX, &scaleY);
        SDL_RenderSetScale(renderer, 1.0f, 1.0f);
        SDL_RenderGetViewport(renderer, &viewport);
        SDL_RenderSetScale(renderer, scaleX, scaleY);
        area = &viewport;
    }
    pixels = malloc((size_t)area->w * area->h * 3);
    if (pixels != 0 &&
        SDL_RenderReadPixels(renderer, area, SDL_PIXELFORMAT_RGB24, pixels,
                             area->w * 3) != 0) {
        free(pixels);
        pixels = 0;
    }
    message = SdlSaveScreenshot(pixels, area->w, area->h, 0);
    free(pixels);
    return message;
}

static int ScreenshotMessageUp(void)
{
    return g_szScreenshotMessage[0] != 0 &&
        !SDL_TICKS_PASSED(SDL_GetTicks(), g_dwScreenshotMessageEnd);
}

/* The palette's lightest entry, or its darkest; each entry is B, G, R and
   an unused byte. */
static unsigned char ScreenshotPaletteExtreme(const unsigned char *palette,
                                              int lightest)
{
    int best;
    int bestLuma;
    int index;
    int luma;

    best = 0;
    bestLuma = lightest ? -1 : 0x7fffffff;
    for (index = 0; index < 256; index++) {
        luma = palette[index * 4 + 2] * 2 + palette[index * 4 + 1] * 5 +
               palette[index * 4];
        if (lightest ? luma > bestLuma : luma < bestLuma) {
            best = index;
            bestLuma = luma;
        }
    }
    return (unsigned char)best;
}

/* Draws text at (x, y) of the frame in one colour, in a font laid out as
   FONTS.FNT's: the height, the ink and background colours, the widths, the
   offsets' low and high bytes, then the bitmaps. */
static void DrawScreenshotText(unsigned char *frame, const unsigned char *font,
                               const char *text, int x, int y,
                               unsigned char colour)
{
    const unsigned char *glyph;
    unsigned char character;
    unsigned char value;
    int column;
    int height;
    int offset;
    int row;
    int width;

    height = font[0] | font[1] << 8;
    for (; *text != 0; text++) {
        character = (unsigned char)*text;
        width = font[4 + character];
        offset = font[0x104 + character] | font[0x204 + character] << 8;
        glyph = font + offset;
        for (row = 0; row < height && offset >= 772; row++) {
            for (column = 0; column < width; column++) {
                value = glyph[row * width + column];
                if (value == 0xff || value == font[3] || x + column < 0 ||
                    x + column >= SDL_PORT_FRAME_WIDTH || y + row < 0 ||
                    y + row >= SDL_PORT_FRAME_HEIGHT)
                    continue;
                frame[(y + row) * SDL_PORT_FRAME_WIDTH + x + column] = colour;
            }
        }
        x += width;
    }
}

/* Draws text centred at row y of the copy of the frame, lightest on a
   shadow in the darkest, to read on any palette. */
static void DrawScreenshotLine(const unsigned char *font,
                               const unsigned char *palette, const char *text,
                               int y)
{
    const char *character;
    int width;
    int x;

    width = 0;
    for (character = text; *character != 0; character++)
        width += font[4 + (unsigned char)*character];
    x = (SDL_PORT_FRAME_WIDTH - width) / 2;
    DrawScreenshotText(g_abScreenshotFrame, font, text, x + 1, y + 1,
                       ScreenshotPaletteExtreme(palette, 0));
    DrawScreenshotText(g_abScreenshotFrame, font, text, x, y,
                       ScreenshotPaletteExtreme(palette, 1));
}

const unsigned char *SdlScreenshotFrame(const unsigned char *pixels,
                                        const unsigned char *palette)
{
    const unsigned char *font;
    int height;

    g_bScreenshotMessageShown = ScreenshotMessageUp();
    SDL_strlcpy(g_szWaitNoteShown, g_szWaitNote, sizeof(g_szWaitNoteShown));
    /* Font 1, which the game loads early and never lets go. */
    font = apTextFonts[1];
    if ((!g_bScreenshotMessageShown && g_szWaitNote[0] == 0) || font == 0 ||
        pixels == 0 || palette == 0)
        return pixels;
    height = font[0] | font[1] << 8;
    if (height < 1 || height > 16)
        return pixels;
    memcpy(g_abScreenshotFrame, pixels, sizeof(g_abScreenshotFrame));
    if (g_bScreenshotMessageShown)
        DrawScreenshotLine(font, palette, g_szScreenshotMessage, 2);
    if (g_szWaitNote[0] != 0)
        DrawScreenshotLine(font, palette, g_szWaitNote,
                           SDL_PORT_FRAME_HEIGHT / 3 - height / 2);
    return g_abScreenshotFrame;
}

int SdlScreenshotMessageChanged(void)
{
    return g_bScreenshotMessageShown != ScreenshotMessageUp() ||
        strcmp(g_szWaitNoteShown, g_szWaitNote) != 0;
}

void SdlShowWaitNote(const char *text)
{
    SDL_strlcpy(g_szWaitNote, text != 0 ? text : "", sizeof(g_szWaitNote));
}
