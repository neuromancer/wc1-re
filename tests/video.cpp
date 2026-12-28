/* Headless regression for repainting a flight transition with the cursor hidden. */
#include "wc1.h"
#include <stdlib.h>

static void Require(bool condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "%s\n", message);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    static unsigned char pixels[320 * 200];
    static unsigned char palette[256 * 4];
    const Uint8 windowEvents[] = {SDL_WINDOWEVENT_EXPOSED, SDL_WINDOWEVENT_RESTORED};
    const SDL_Rect centre = {160, 100, 1, 1};

    SDL_SetMainReady();
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
    Require(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0, "Cannot start dummy video");
    SDL_Window *window = SDL_CreateWindow("test", 0, 0, 320, 200, SDL_WINDOW_HIDDEN);
    Require(window && SdlInitializeVideo(window), "Cannot initialize indexed renderer");
    hMainWindow = window;
    SdlStartEventPump();
    SDL_Renderer *renderer = SDL_GetRenderer(window);
    /* A render target retains its pixels across presents. */
    SDL_Texture *target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                            SDL_TEXTUREACCESS_TARGET, 320, 200);
    Require(target && SDL_SetRenderTarget(renderer, target) == 0, "Cannot set render target");

    memset(pixels, 1, sizeof(pixels));
    palette[4 + 2] = 196;
    Require(SdlPresentIndexedFrame(pixels, palette), "Cannot present the flight frame");
    memset(pixels, 0, sizeof(pixels));
    memset(palette, 0, sizeof(palette));
    stMouseCursorState.viewport = NULL;
    nMouseCursorShowCount = 0;
    for (Uint8 type : windowEvents) {
        SDL_Event event = {};
        event.type = SDL_WINDOWEVENT;
        event.window.windowID = SDL_GetWindowID(window);
        event.window.event = type;
        Require(SDL_RenderClear(renderer) == 0, "Cannot blank the target");
        Require(SDL_PushEvent(&event) == 1, "Cannot queue the window event");
        ThrottleFrameAndDrawFps(0);
        Uint8 pixel[4] = {};
        Require(SDL_RenderReadPixels(renderer, &centre, SDL_PIXELFORMAT_RGBA32,
                                     pixel, sizeof(pixel)) == 0, "Cannot read the repainted frame");
        Require(pixel[0] == 196, "Hidden-cursor frame did not repaint the saved pixels");
    }

    SDL_SetRenderTarget(renderer, NULL);
    SDL_DestroyTexture(target);
    SdlShutdownVideo();
    SDL_DestroyWindow(window);
    SDL_Quit();
    puts("Hidden-cursor window redraw passed");
    return 0;
}
