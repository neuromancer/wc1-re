/* PNG files of RGB pictures (png.c). */
#ifndef SDL_PORT_PNG_H
#define SDL_PORT_PNG_H

#ifdef __cplusplus
extern "C" {
#endif

/* Writes width x height RGB pixels, three bytes each and rows packed, as a
   PNG file; bottomUp when the rows are stored bottom row first, as OpenGL
   reads them. 0 on failure. */
int SdlWritePng(const char *path, const unsigned char *pixels, int width,
                int height, int bottomUp);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_PNG_H */
