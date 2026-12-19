/* The Win32 threads and events the ix code uses (ix_mixer_thread_proc and
 * hAudioWakeEvent), on SDL threads, mutexes and conditions. */
#include "wc1sdl.h"
#include "sdl2-re/sync.h"

enum SdlHandleType {
    SDL_PORT_HANDLE_EVENT,
    SDL_PORT_HANDLE_THREAD
};

typedef struct SdlHandle {
    enum SdlHandleType type;
    SdlSyncEvent *event;
    SDL_Thread *thread;
    LPTHREAD_START_ROUTINE startRoutine;
    LPVOID parameter;
    DWORD result;
    BOOL joined;
} SdlHandle;

static int SdlThreadEntry(void *parameter)
{
    SdlHandle *handle;

    handle = parameter;
    handle->result = handle->startRoutine(handle->parameter);
    return handle->result;
}

HANDLE CreateEventA(LPVOID security, BOOL manualReset, BOOL initialState,
                    const char *name)
{
    SdlHandle *handle;

    (void)security;
    (void)name;
    handle = (SdlHandle *)SDL_calloc(1, sizeof(*handle));
    if (handle == 0)
        return 0;
    handle->type = SDL_PORT_HANDLE_EVENT;
    handle->event = SdlCreateSyncEvent(manualReset, initialState);
    if (handle->event == NULL) {
        CloseHandle(handle);
        return 0;
    }
    return handle;
}

HANDLE CreateThread(LPVOID attributes, size_t stackSize,
                    LPTHREAD_START_ROUTINE startRoutine, LPVOID parameter,
                    DWORD creationFlags, DWORD *threadId)
{
    SdlHandle *handle;

    (void)attributes;
    (void)stackSize;
    (void)creationFlags;
    handle = (SdlHandle *)SDL_calloc(1, sizeof(*handle));
    if (handle == 0)
        return 0;
    handle->type = SDL_PORT_HANDLE_THREAD;
    handle->startRoutine = startRoutine;
    handle->parameter = parameter;
    handle->thread = SDL_CreateThread(SdlThreadEntry, "wc1", handle);
    if (handle->thread == 0) {
        SDL_free(handle);
        return 0;
    }
    if (threadId != 0)
        *threadId = (DWORD)SDL_GetThreadID(handle->thread);
    return handle;
}

BOOL SetEvent(HANDLE eventHandle)
{
    SdlHandle *event;

    if (eventHandle == 0 || eventHandle == INVALID_HANDLE_VALUE)
        return FALSE;
    event = (SdlHandle *)eventHandle;
    if (event->type != SDL_PORT_HANDLE_EVENT)
        return FALSE;
    SdlSignalSyncEvent(event->event);
    return TRUE;
}

BOOL ResetEvent(HANDLE eventHandle)
{
    SdlHandle *event;

    if (eventHandle == 0 || eventHandle == INVALID_HANDLE_VALUE)
        return FALSE;
    event = (SdlHandle *)eventHandle;
    if (event->type != SDL_PORT_HANDLE_EVENT)
        return FALSE;
    SdlResetSyncEvent(event->event);
    return TRUE;
}

DWORD WaitForSingleObject(HANDLE objectHandle, DWORD milliseconds)
{
    SdlHandle *object;
    int result;

    if (objectHandle == 0 || objectHandle == INVALID_HANDLE_VALUE)
        return WAIT_TIMEOUT;
    object = (SdlHandle *)objectHandle;
    if (object->type == SDL_PORT_HANDLE_THREAD) {
        if (!object->joined) {
            SDL_WaitThread(object->thread, 0);
            object->joined = TRUE;
            object->thread = 0;
        }
        return WAIT_OBJECT_0;
    }
    result = SdlWaitSyncEvent(object->event, milliseconds);
    return result == 0 ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

BOOL CloseHandle(HANDLE objectHandle)
{
    SdlHandle *object;

    if (objectHandle == 0 || objectHandle == INVALID_HANDLE_VALUE)
        return FALSE;
    object = (SdlHandle *)objectHandle;
    if (object->type == SDL_PORT_HANDLE_THREAD && !object->joined) {
        SDL_WaitThread(object->thread, 0);
        object->joined = TRUE;
        object->thread = 0;
    }
    SdlDestroySyncEvent(object->event);
    SDL_free(object);
    return TRUE;
}

HANDLE GetCurrentThread(void)
{
    return 0;
}

BOOL SetThreadPriority(HANDLE thread, int priority)
{
    (void)thread;
    (void)priority;
    return SDL_SetThreadPriority(SDL_THREAD_PRIORITY_HIGH) == 0;
}
