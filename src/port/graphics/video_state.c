#include "video_internal.h"
#include "sdl2-re/viewport.h"
#include "wcdata.h"

static SdlVideoBackend g_videoBackend;
static float g_afThrusterScreenX[SPACE_OBJECT_COUNT];
static float g_afThrusterScreenY[SPACE_OBJECT_COUNT];

void SdlSetThrusterScreenPosition(short object, float x, float y)
{
    g_afThrusterScreenX[object] = x;
    g_afThrusterScreenY[object] = y;
}

void SdlGetThrusterScreenPosition(short object, float *x, float *y)
{
    *x = g_afThrusterScreenX[object];
    *y = g_afThrusterScreenY[object];
}

void SdlSetVideoBackend(SdlVideoBackend backend)
{
    if (backend == SDL_PORT_VIDEO_BACKEND_GL_SHARP_BILINEAR)
        g_videoBackend = backend;
    else
        g_videoBackend = SDL_PORT_VIDEO_BACKEND_INDEXED;
}

int SdlUsingGlRenderer(void)
{
    return g_videoBackend == SDL_PORT_VIDEO_BACKEND_GL_SHARP_BILINEAR;
}

int SdlConfigureVideoWindow(Uint32 *windowFlags)
{
    if (windowFlags == 0)
        return 0;
    if (!SdlUsingGlRenderer())
        return 1;
    if (SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) != 0 ||
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2) != 0 ||
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
                            SDL_GL_CONTEXT_PROFILE_CORE) != 0 ||
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1) != 0)
        return 0;
#ifdef __APPLE__
    if (SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS,
                            SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG) != 0)
        return 0;
#endif
    *windowFlags |= SDL_WINDOW_OPENGL;
    return 1;
}

/* Mode 13h artwork is composed for a 4:3 display. */
static const SdlDisplayGeometry g_display = {
    SDL_PORT_FRAME_WIDTH, SDL_PORT_FRAME_HEIGHT,
    SDL_PORT_DISPLAY_ASPECT_WIDTH, SDL_PORT_DISPLAY_ASPECT_HEIGHT
};

SDL_Rect SdlCalculateOutputViewport(int width, int height)
{
    return SdlFitViewport(width, height, g_display.aspectWidth, g_display.aspectHeight);
}

int SdlMapLogicalToWindow(SDL_Window *window, int logicalX, int logicalY,
                          int *windowX, int *windowY)
{
    return SdlLogicalToWindow(&g_display, window, logicalX, logicalY, windowX, windowY);
}

int SdlMapWindowToLogical(SDL_Window *window, int windowX, int windowY,
                          int *logicalX, int *logicalY)
{
    return SdlWindowToLogical(&g_display, window, windowX, windowY, logicalX, logicalY);
}
