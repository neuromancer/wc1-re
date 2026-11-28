/* Folders the port writes the player's files to. It keeps away from wc1.h,
 * whose Win32 stand-ins would hide the real Windows headers. */
#include "platform/folders.h"

#include <SDL.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <wchar.h>
#include <windows.h>
#include <shlobj.h>
#else
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#endif

#define SDL_PORT_SCREENSHOT_FOLDER "Wing Commander Screenshots"

#if defined(_WIN32)

void SdlGetScreenshotFolder(char *path, size_t size)
{
    wchar_t pictures[MAX_PATH];
    wchar_t *folder;
    char *pictures8;

    path[0] = 0;
    if (SHGetFolderPathW(0, CSIDL_MYPICTURES | CSIDL_FLAG_CREATE, 0,
                         SHGFP_TYPE_CURRENT, pictures) != S_OK)
        return;
    pictures8 = SDL_iconv_string("UTF-8", "UTF-16LE", (const char *)pictures,
                                 (wcslen(pictures) + 1) * sizeof(wchar_t));
    if (pictures8 == 0)
        return;
    SDL_snprintf(path, size, "%s\\%s", pictures8, SDL_PORT_SCREENSHOT_FOLDER);
    SDL_free(pictures8);
    folder = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", path,
                                         strlen(path) + 1);
    if (folder == 0 || (!CreateDirectoryW(folder, 0) &&
                        GetLastError() != ERROR_ALREADY_EXISTS))
        path[0] = 0;
    SDL_free(folder);
}

#elif defined(__APPLE__)

void SdlGetScreenshotFolder(char *path, size_t size)
{
    const char *home;

    path[0] = 0;
    home = getenv("HOME");
    if (home != 0 && home[0] != 0)
        SDL_snprintf(path, size, "%s/Desktop", home);
}

#else

/* XDG_PICTURES_DIR from user-dirs.dirs, as xdg-user-dirs writes it:
   "$HOME/Pictures" or an absolute path, in double quotes. */
static int GetXdgPicturesFolder(char *path, size_t size)
{
    const char *configHome;
    const char *home;
    char file[1024];
    char line[1024];
    char *value;
    char *end;
    FILE *dirs;
    int found;

    home = getenv("HOME");
    if (home == 0 || home[0] == 0)
        return 0;
    configHome = getenv("XDG_CONFIG_HOME");
    if (configHome != 0 && configHome[0] != 0)
        SDL_snprintf(file, sizeof(file), "%s/user-dirs.dirs", configHome);
    else
        SDL_snprintf(file, sizeof(file), "%s/.config/user-dirs.dirs", home);
    dirs = fopen(file, "r");
    if (dirs == 0)
        return 0;
    found = 0;
    while (!found && fgets(line, sizeof(line), dirs) != 0) {
        if (strncmp(line, "XDG_PICTURES_DIR=\"", 18) != 0)
            continue;
        value = line + 18;
        end = strchr(value, '"');
        if (end == 0)
            continue;
        *end = 0;
        if (strncmp(value, "$HOME", 5) == 0)
            SDL_snprintf(path, size, "%s%s", home, value + 5);
        else
            SDL_snprintf(path, size, "%s", value);
        found = path[0] == '/';
    }
    fclose(dirs);
    return found;
}

void SdlGetScreenshotFolder(char *path, size_t size)
{
    char pictures[1024];

    path[0] = 0;
    if (!GetXdgPicturesFolder(pictures, sizeof(pictures)))
        return;
    SDL_snprintf(path, size, "%s/%s", pictures, SDL_PORT_SCREENSHOT_FOLDER);
    if (mkdir(path, 0755) != 0 && errno != EEXIST)
        path[0] = 0;
}

#endif
