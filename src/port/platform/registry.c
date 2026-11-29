/* The Kilrathi Saga's registry values, kept in wc1-modern.cfg one
 * "Name=value" line each. */
#include "wc1.h"

#include <stdlib.h>

static const char *const g_apszSdlRegistryValues[] = {"MusicVolume", "SFXVolume", "Cheater"};

#define SDL_REGISTRY_VALUES SDL_arraysize(g_apszSdlRegistryValues)

typedef struct SdlRegistryKey {
    DWORD values[SDL_REGISTRY_VALUES];
    int present[SDL_REGISTRY_VALUES];
    char *path;
} SdlRegistryKey;

static int SdlFindRegistryValue(const char *name, size_t length)
{
    size_t value;

    for (value = 0; value < SDL_REGISTRY_VALUES; value++) {
        if (strlen(g_apszSdlRegistryValues[value]) == length &&
            strncmp(name, g_apszSdlRegistryValues[value], length) == 0)
            return (int)value;
    }
    return -1;
}

/* Each line on its own, so that a missing or unknown one leaves the others. */
static void SdlReadRegistryValues(SdlRegistryKey *key, const char *contents)
{
    const char *line;
    const char *separator;
    char *end;
    size_t length;
    unsigned long number;
    int value;

    for (line = contents; *line != '\0'; line += length + (line[length] == '\n')) {
        length = strcspn(line, "\n");
        separator = memchr(line, '=', length);
        if (separator == NULL)
            continue;
        value = SdlFindRegistryValue(line, (size_t)(separator - line));
        number = strtoul(separator + 1, &end, 10);
        if (*end == '\r')
            end++;
        if (value >= 0 && end > separator + 1 && end == line + length) {
            key->values[value] = (DWORD)number;
            key->present[value] = 1;
        }
    }
}

DWORD RegOpenKeyExA(HKEY root, const char *subkey, DWORD options,
                    DWORD access, HKEY *result)
{
    SdlRegistryKey *key;
    char *directory;
    unsigned char *contents;
    size_t contentsSize;
    size_t pathSize;

    (void)root;
    (void)subkey;
    (void)options;
    (void)access;
    key = (SdlRegistryKey *)SDL_calloc(1, sizeof(*key));
    if (key == 0)
        return ERROR_FILE_NOT_FOUND;
    directory = SDL_GetPrefPath("Origin Systems", "WC Kilrathi Saga");
    if (directory == 0) {
        SDL_free(key);
        return ERROR_FILE_NOT_FOUND;
    }
    pathSize = strlen(directory) + sizeof("wc1-modern.cfg");
    key->path = (char *)SDL_malloc(pathSize);
    if (key->path == 0) {
        SDL_free(directory);
        SDL_free(key);
        return ERROR_FILE_NOT_FOUND;
    }
    SDL_snprintf(key->path, pathSize, "%swc1-modern.cfg", directory);
    SDL_free(directory);
    contents = (unsigned char *)SDL_LoadFile(key->path, &contentsSize);
    if (contents != 0) {
        SdlReadRegistryValues(key, (const char *)contents);
        SDL_free(contents);
    }
    *result = (HKEY)key;
    return ERROR_SUCCESS;
}

DWORD RegQueryValueExA(HKEY handle, const char *name, DWORD *reserved,
                       DWORD *type, BYTE *data, DWORD *size)
{
    SdlRegistryKey *key;
    int value;

    (void)reserved;
    key = (SdlRegistryKey *)handle;
    value = SdlFindRegistryValue(name, strlen(name));
    if (value < 0 || !key->present[value] || *size < sizeof(key->values[value]))
        return ERROR_FILE_NOT_FOUND;
    memcpy(data, &key->values[value], sizeof(key->values[value]));
    *size = sizeof(key->values[value]);
    if (type != 0)
        *type = REG_DWORD;
    return ERROR_SUCCESS;
}

DWORD RegSetValueExA(HKEY handle, const char *name, DWORD reserved,
                     DWORD type, const BYTE *data, DWORD size)
{
    SdlRegistryKey *key;
    SDL_RWops *file;
    char contents[128];
    size_t index;
    int length;
    int value;

    (void)reserved;
    key = (SdlRegistryKey *)handle;
    value = SdlFindRegistryValue(name, strlen(name));
    if (type != REG_DWORD || size < sizeof(key->values[0]) || value < 0)
        return ERROR_FILE_NOT_FOUND;
    memcpy(&key->values[value], data, sizeof(key->values[value]));
    key->present[value] = 1;
    /* Every value, in this order: earlier builds read the file only so. */
    length = 0;
    for (index = 0; index < SDL_REGISTRY_VALUES; index++)
        length += snprintf(contents + length, sizeof(contents) - (size_t)length, "%s=%u\n",
                           g_apszSdlRegistryValues[index], (unsigned int)key->values[index]);
    file = SDL_RWFromFile(key->path, "wb");
    if (file == 0)
        return ERROR_FILE_NOT_FOUND;
    SDL_RWwrite(file, contents, 1, (size_t)length);
    SDL_RWclose(file);
    return ERROR_SUCCESS;
}

DWORD RegCloseKey(HKEY handle)
{
    SdlRegistryKey *key;

    key = (SdlRegistryKey *)handle;
    SDL_free(key->path);
    SDL_free(key);
    return ERROR_SUCCESS;
}
