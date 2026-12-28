#include "wc1.h"

#include "video_internal.h"
#include "graphics/screenshot.h"

#include <stdlib.h>

static SDL_Renderer *g_pSdlRenderer;
static unsigned int g_dwSdlStaticNoiseSeed = 0x1f123bb5U;
static SDL_Texture *g_pSdlFrameTexture;
static const unsigned char *g_pSdlPresentedPalette;
static Uint32 g_adwSdlFramePixels[
    SDL_PORT_FRAME_WIDTH * SDL_PORT_FRAME_HEIGHT];

/* EGA filter (--ega): the DOS game's EGA mode used .E* resources with fixed
 * colours. With only VGA data, the frame goes through CONVERT.PAL's table,
 * two EGA indices per byte, in a checkerboard. */
static int g_bEgaDitherEnabled;
static unsigned char g_abEgaDitherPixels[
    SDL_PORT_FRAME_WIDTH * SDL_PORT_FRAME_HEIGHT];
/* Both host renderers accept a complete 256-entry [B,G,R,pad] palette even
 * though converted pixels only use the first 16 entries. */
static unsigned char g_abEgaDitherPalette[256 * 4];

static const unsigned char g_abEgaDitherTable[256] = {
    0x00, 0x00, 0x00, 0x80, 0x80, 0x88, 0x88, 0x78, 0x78, 0x77, 0x77, 0x77, 0xf7, 0xf7, 0xff, 0xff,
    0xff, 0xff, 0xf7, 0x7f, 0x76, 0x76, 0x76, 0x76, 0x76, 0x86, 0x86, 0x86, 0x08, 0x08, 0x00, 0x00,
    0xff, 0xf7, 0x77, 0x79, 0x99, 0x99, 0x91, 0x11, 0x11, 0x11, 0x11, 0x01, 0x01, 0x00, 0x00, 0x00,
    0xff, 0xf7, 0x77, 0x79, 0x79, 0x89, 0x89, 0x81, 0x81, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00,
    0xff, 0xfe, 0xee, 0xee, 0xee, 0xee, 0xee, 0xee, 0xee, 0xec, 0xec, 0xcc, 0xcc, 0xc4, 0xc4, 0xc4,
    0xc4, 0xc4, 0xc4, 0x44, 0x44, 0x44, 0x44, 0x44, 0x04, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xff, 0xf7, 0xfd, 0x3d, 0x3d, 0x9d, 0x9d, 0x35, 0x95, 0x95, 0x15, 0x15, 0x15, 0x10, 0x00, 0x00,
    0xff, 0xf7, 0x77, 0x77, 0x76, 0x76, 0x66, 0x66, 0x64, 0x64, 0x06, 0x06, 0x06, 0x00, 0x00, 0x00,
    0xff, 0xff, 0xfc, 0x77, 0xcc, 0xcc, 0xcc, 0xc6, 0xc6, 0x64, 0x64, 0x48, 0x04, 0x00, 0x00, 0x00,
    0xff, 0xff, 0xfb, 0xb7, 0xb7, 0xb3, 0xb3, 0x33, 0x39, 0x39, 0x31, 0x90, 0x11, 0x01, 0x01, 0x00,
    0xff, 0xfe, 0xeb, 0xea, 0xaa, 0xaa, 0xaa, 0xa6, 0x22, 0x26, 0x88, 0x88, 0x80, 0x00, 0x00, 0x00,
    0xff, 0xf7, 0x77, 0x77, 0xc7, 0xc6, 0xd5, 0xd5, 0x55, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xee, 0xee, 0xea, 0xaa, 0xaa, 0xaa, 0xa2, 0x22, 0x22, 0x22, 0x22, 0x22, 0x82, 0x02, 0x00, 0x00,
    0xff, 0xfa, 0xfa, 0x7a, 0x7a, 0x7a, 0x72, 0x72, 0x72, 0x82, 0x82, 0x88, 0x80, 0x00, 0x00, 0x00,
    0x80, 0x08, 0x82, 0x82, 0x72, 0x7a, 0xa7, 0xeb, 0xfe, 0x86, 0x86, 0x76, 0x76, 0x76, 0xe6, 0xee,
    0xff, 0x77, 0x77, 0x77, 0x76, 0x86, 0x06, 0x06, 0x04, 0x04, 0x46, 0x64, 0x46, 0x66, 0x66, 0x66,
};

/* Standard IBM EGA/VGA 16-color hardware palette, R/G/B 0-255. */
static const unsigned char g_abEgaHardwarePaletteRgb[16][3] = {
    {0x00, 0x00, 0x00}, {0x00, 0x00, 0xaa}, {0x00, 0xaa, 0x00}, {0x00, 0xaa, 0xaa},
    {0xaa, 0x00, 0x00}, {0xaa, 0x00, 0xaa}, {0xaa, 0x55, 0x00}, {0xaa, 0xaa, 0xaa},
    {0x55, 0x55, 0x55}, {0x55, 0x55, 0xff}, {0x55, 0xff, 0x55}, {0x55, 0xff, 0xff},
    {0xff, 0x55, 0x55}, {0xff, 0x55, 0xff}, {0xff, 0xff, 0x55}, {0xff, 0xff, 0xff},
};

void SdlEnableEgaDither(void)
{
    int index;

    g_bEgaDitherEnabled = 1;
    for (index = 0; index < 16; index++) {
        /* Same [B,G,R,pad] layout SdlPresentIndexedFrame reads below. */
        g_abEgaDitherPalette[index * 4 + 0] =
            g_abEgaHardwarePaletteRgb[index][2];
        g_abEgaDitherPalette[index * 4 + 1] =
            g_abEgaHardwarePaletteRgb[index][1];
        g_abEgaDitherPalette[index * 4 + 2] =
            g_abEgaHardwarePaletteRgb[index][0];
        g_abEgaDitherPalette[index * 4 + 3] = 0;
    }
}

int SdlInitializeVideo(SDL_Window *window)
{
    SdlShutdownVideo();
    if (SdlUsingGlRenderer())
        return SdlGlRendererInitialize(window);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    g_pSdlRenderer =
        SDL_CreateRenderer(window, -1,
                           SDL_RENDERER_ACCELERATED |
                               SDL_RENDERER_PRESENTVSYNC);
    if (g_pSdlRenderer == 0)
        g_pSdlRenderer =
            SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (g_pSdlRenderer == 0)
        return 0;
    g_pSdlFrameTexture =
        SDL_CreateTexture(g_pSdlRenderer, SDL_PIXELFORMAT_ARGB8888,
                          SDL_TEXTUREACCESS_STREAMING,
                          SDL_PORT_FRAME_WIDTH,
                          SDL_PORT_FRAME_HEIGHT);
    if (g_pSdlFrameTexture == 0) {
        SdlShutdownVideo();
        return 0;
    }
    SDL_SetRenderDrawColor(g_pSdlRenderer, 0, 0, 0, SDL_ALPHA_OPAQUE);
    SDL_RenderClear(g_pSdlRenderer);
    SDL_RenderPresent(g_pSdlRenderer);
    return 1;
}

static int SdlComputeFrameDestRect(SDL_Rect *dest)
{
    int height;
    int width;

    if (SDL_GetRendererOutputSize(g_pSdlRenderer, &width, &height) != 0)
        return 0;
    *dest = SdlCalculateOutputViewport(width, height);
    return 1;
}

void SdlShutdownVideo(void)
{
    g_pSdlPresentedPalette = 0;
    SdlGlRendererShutdown();
    if (g_pSdlFrameTexture != 0) {
        SDL_DestroyTexture(g_pSdlFrameTexture);
        g_pSdlFrameTexture = 0;
    }
    if (g_pSdlRenderer != 0) {
        SDL_DestroyRenderer(g_pSdlRenderer);
        g_pSdlRenderer = 0;
    }
}

/* The indexed backend's last frame and palette, before EGA dithering. */
static unsigned char g_abSdlLastFrame[SDL_PORT_FRAME_WIDTH *
                                      SDL_PORT_FRAME_HEIGHT];
static unsigned char g_abSdlLastPalette[256 * 4];

/* Draws the frame in dest through the palette. */
static int SdlDrawIndexedFrame(const unsigned char *pixels,
                               const unsigned char *palette,
                               const SDL_Rect *dest)
{
    int pixel;

    pixel = 0;
    while (pixel < SDL_PORT_FRAME_WIDTH * SDL_PORT_FRAME_HEIGHT) {
        int paletteOffset;
        unsigned char colour;

        colour = pixels[pixel];
        paletteOffset = colour * 4;
        g_adwSdlFramePixels[pixel] =
            0xff000000U |
            (Uint32)palette[paletteOffset + 2] << 16 |
            (Uint32)palette[paletteOffset + 1] << 8 |
            palette[paletteOffset];
        pixel++;
    }
    return SDL_UpdateTexture(g_pSdlFrameTexture, 0, g_adwSdlFramePixels,
                             SDL_PORT_FRAME_WIDTH * (int)sizeof(Uint32)) == 0 &&
        SDL_RenderClear(g_pSdlRenderer) == 0 &&
        SDL_RenderCopy(g_pSdlRenderer, g_pSdlFrameTexture, 0, dest) == 0;
}

static int SdlPresentFrame(const unsigned char *pixels,
                           const unsigned char *palette)
{
    SDL_Rect dest;
    int pixel;

    if (g_bEgaDitherEnabled) {
        for (pixel = 0;
             pixel < SDL_PORT_FRAME_WIDTH * SDL_PORT_FRAME_HEIGHT;
             pixel++) {
            int x = pixel % SDL_PORT_FRAME_WIDTH;
            int y = pixel / SDL_PORT_FRAME_WIDTH;
            unsigned char packed = g_abEgaDitherTable[pixels[pixel]];

            g_abEgaDitherPixels[pixel] =
                ((x + y) & 1) ? (packed >> 4) : (packed & 0x0f);
        }
        pixels = g_abEgaDitherPixels;
        palette = g_abEgaDitherPalette;
    }
    if (SdlUsingGlRenderer())
        return SdlGlRendererPresent(pixels, palette);
    if (g_pSdlRenderer == 0 || g_pSdlFrameTexture == 0 ||
        !SdlComputeFrameDestRect(&dest))
        return 0;
    if (dest.w == 0 || dest.h == 0)
        return 1;
    /* A screenshot is the picture without its own message. */
    if (SdlScreenshotRequested()) {
        if (!SdlDrawIndexedFrame(pixels, palette, &dest))
            return 0;
        SdlSaveRendererScreenshot(g_pSdlRenderer, &dest);
    }
    if (!SdlDrawIndexedFrame(SdlScreenshotFrame(pixels, palette), palette,
                             &dest))
        return 0;
    SDL_RenderPresent(g_pSdlRenderer);
    return 1;
}

int SdlPresentIndexedFrame(const unsigned char *pixels,
                           const unsigned char *palette)
{
    if (pixels == 0 || palette == 0)
        return 0;
    g_pSdlPresentedPalette = palette;
    if (!SdlUsingGlRenderer()) {
        memcpy(g_abSdlLastFrame, pixels, sizeof(g_abSdlLastFrame));
        memcpy(g_abSdlLastPalette, palette, sizeof(g_abSdlLastPalette));
    }
    return SdlPresentFrame(pixels, palette);
}

/* Interpolated spaceflight frames present the screen with the game's
   palette as last presented. */
int SdlPresentCurrentFrame(const unsigned char *pixels)
{
    if (g_pSdlPresentedPalette == 0)
        return 0;
    return SdlPresentIndexedFrame(pixels, g_pSdlPresentedPalette);
}

void SdlRedrawLastFrame(void)
{
    if (g_pSdlPresentedPalette == 0)
        return;
    if (SdlUsingGlRenderer())
        SdlGlRendererWaitForVerticalBlank();
    else
        SdlPresentFrame(g_abSdlLastFrame, g_abSdlLastPalette);
}

void SdlWaitForVerticalBlank(void)
{
    SDL_Rect dest;

    /* Palette fades can wait for many retraces between game frames. */
    SDL_PumpEvents();
    if (SdlUsingGlRenderer()) {
        SdlGlRendererWaitForVerticalBlank();
        return;
    }
    if (g_pSdlRenderer == 0 || g_pSdlFrameTexture == 0) {
        SDL_Delay(1);
        return;
    }
    /* A screenshot, or its message coming or going, needs the frame drawn
       again; otherwise the texture holds it as it was. */
    if ((SdlScreenshotRequested() || SdlScreenshotMessageChanged()) &&
        g_pSdlPresentedPalette != 0 &&
        SdlPresentFrame(g_abSdlLastFrame, g_abSdlLastPalette))
        return;
    if (!SdlComputeFrameDestRect(&dest) || dest.w == 0 || dest.h == 0) {
        SDL_Delay(1);
        return;
    }
    SDL_RenderClear(g_pSdlRenderer);
    SDL_RenderCopy(g_pSdlRenderer, g_pSdlFrameTexture, 0, &dest);
    SDL_RenderPresent(g_pSdlRenderer);
}

void SdlBeginSpaceFrame(
    const struct ScreenViewportGeometry *geometry, int viewportMode,
    int fullViewportCopy, unsigned char clearColour)
{
    if (SdlUsingGlRenderer()) {
        SdlGlRendererBeginSpaceFrame(
            geometry, viewportMode, fullViewportCopy, clearColour);
    }
}

void SdlCompleteSpaceFrame(void)
{
    if (SdlUsingGlRenderer())
        SdlGlRendererCompleteSpaceFrame();
}

void SdlCancelSpaceFrame(void)
{
    /* RunSpaceFlight calls this when the spaceflight session ends. */
    SdlEndJoystickSpaceflight();
    if (SdlUsingGlRenderer())
        SdlGlRendererCancelSpaceFrame();
}

int SdlRecordSpaceSprite(
    const struct Viewport *viewport, float x, float y,
    struct Shape *shape, short frame, short angle, short scale,
    short flip)
{
    /* DOS EGA mode composes converted EGA shapes into its 320x200 indexed
     * frame.  Keep that composition point: the enhanced layer contains VGA
     * indices and cannot be sampled through the fixed 16-colour palette. */
    if (!SdlUsingGlRenderer() || g_bEgaDitherEnabled)
        return 0;
    return SdlGlRendererRecordSpaceSprite(
        viewport, x, y, shape, frame, angle, scale, flip);
}

/* Display static, which the Kilrathi Saga dropped, from a generator of its
 * own so the game's random sequence is not consumed. */
static unsigned int SdlNextStaticNoise(void)
{
    g_dwSdlStaticNoiseSeed ^= g_dwSdlStaticNoiseSeed << 13;
    g_dwSdlStaticNoiseSeed ^= g_dwSdlStaticNoiseSeed >> 17;
    g_dwSdlStaticNoiseSeed ^= g_dwSdlStaticNoiseSeed << 5;
    return g_dwSdlStaticNoiseSeed;
}

void SdlDrawViewportStatic(struct Viewport *viewport, int effect,
                              unsigned short colour)
{
    unsigned int sample;
    short bright;
    short x;
    short y;

    if (viewport == 0 || viewport->pixels == 0)
        return;
    /* The two call sites use effect 1 for a damaged display and 3 for the
     * heavier comm dropout, so the busier pattern goes to the latter. */
    bright = (effect >= 3 ? 1 : 2);
    for (y = viewport->top; y <= viewport->bottom; y++) {
        for (x = viewport->left; x <= viewport->right; x++) {
            sample = SdlNextStaticNoise() >> 16;
            if ((short)(sample & 3) > bright)
                continue;
            DrawViewportPixel(viewport, x, y,
                              ((sample & 4) != 0 ? colour
                                                        : cBlackColour));
        }
    }
}
