/* Screenshots (screenshot.c). */
#ifndef SDL_PORT_SCREENSHOT_H
#define SDL_PORT_SCREENSHOT_H

#include <SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Cmd+S on macOS and Alt+S elsewhere: the frame presented next is saved. */
void SdlRequestScreenshot(void);
int SdlScreenshotRequested(void);
/* Saves the picture being presented, RGB as SdlWritePng takes it (NULL
   when it could not be read), and starts the message, which it returns. */
const char *SdlSaveScreenshot(const unsigned char *pixels, int width,
                              int height, int bottomUp);
/* The same for what a renderer drew in area, in output pixels, or in its
   viewport for NULL. */
const char *SdlSaveRendererScreenshot(SDL_Renderer *renderer,
                                      const SDL_Rect *area);
/* The 320x200 frame to show: pixels, or while the message or the wait note
   is up, a copy with them drawn in the game's font, in palette's colours. */
const unsigned char *SdlScreenshotFrame(const unsigned char *pixels,
                                        const unsigned char *palette);
/* Whether the message or the wait note has come or gone since a frame was
   last shown. */
int SdlScreenshotMessageChanged(void);
/* A line across the frame while the game stands still in a wait of the
   co-op session's ("MANIAC paused"), until NULL or "" clears it. */
void SdlShowWaitNote(const char *text);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_SCREENSHOT_H */
