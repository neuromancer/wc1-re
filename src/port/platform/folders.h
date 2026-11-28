/* Folders the port writes the player's files to (folders.c). */
#ifndef SDL_PORT_FOLDERS_H
#define SDL_PORT_FOLDERS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The folder for screenshots, as ScummVM picks it: the desktop on macOS,
   and "Wing Commander Screenshots" in the user's pictures folder on Windows
   and in the XDG one elsewhere, made when missing. An empty path, for the
   current folder, when there is none. */
void SdlGetScreenshotFolder(char *path, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_FOLDERS_H */
