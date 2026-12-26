#include "log.h"
#include "../common/clock.h"
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char* g_LogName;
static bool        g_FsReady, g_SdReady;

void Log_SetName(const char* name) { g_LogName = name; }

bool Overlay_OpenSdCard()
{
    // mounting it twice fails, so threads can't do that at the same time
    static Mutex lock;
    mutexLock(&lock);
    g_FsReady = g_FsReady || R_SUCCEEDED(fsInitialize());
    g_SdReady = g_SdReady || (g_FsReady && R_SUCCEEDED(fsdevMountSdmc()));
    const bool ready = g_SdReady;
    mutexUnlock(&lock);
    return ready;
}

bool Overlay_ReplaceFile(const char* path, const char* temporary, const void* data, size_t size)
{
    Result commit = 0;
    struct stat info;
    const bool is_missing = stat(path, &info) != 0;
    bool ok = !is_missing || errno == ENOENT;
    // if the last time was cut off, the temporary one can be the only copy
    if (is_missing && ok)
        ok = rename(temporary, path) == 0 ? R_SUCCEEDED(commit = fsdevCommitDevice("sdmc")) : errno == ENOENT;
    FILE* f = ok ? fopen(temporary, "wb") : nullptr;
    ok = f != nullptr && fwrite(data, 1, size, f) == size && fflush(f) == 0 && fsync(fileno(f)) == 0;
    if (f != nullptr)
        ok = fclose(f) == 0 && ok;
    // kaihen does this after each change too
    ok = ok && R_SUCCEEDED(commit = fsdevCommitDevice("sdmc"));
    // half a file must not be taken for a copy
    if (!ok && f != nullptr)
        remove(temporary);
    // renaming can't replace a file on the sd card
    ok = ok && (remove(path) == 0 || errno == ENOENT) && rename(temporary, path) == 0 && R_SUCCEEDED(commit = fsdevCommitDevice("sdmc"));
    if (!ok)
        Overlay_Log("can't write %s: 0x%x", path, R_FAILED(commit) ? commit : fsdevGetLastResult());
    return ok;
}

bool Log_GetPath(char* out, size_t size, const char* format)
{
    snprintf(out, size, format, g_LogName);
    return Overlay_OpenSdCard();
}

void Overlay_Log(const char* fmt, ...)
{
    static bool started;
    char path[128];
    if (!Log_GetPath(path, sizeof(path), "sdmc:/logs/%s.log"))
        return;
    // or two threads could both start a new file
    static Mutex lock;
    mutexLock(&lock);
    if (!started)
        mkdir("sdmc:/logs", 0777);
    FILE* f = fopen(path, started ? "a" : "w");
    if (f == nullptr)
        return mutexUnlock(&lock);
    started = true;
    fprintf(f, "%8.2f ", NowNs() / 1e9);
    va_list args;
    va_start(args, fmt);
    vfprintf(f, fmt, args);
    va_end(args);
    fputc('\n', f);
    fclose(f);
    mutexUnlock(&lock);
}

// assert calls this, also in imgui. otherwise a plugin that stops because of one would leave no trace
extern "C" [[noreturn]] void __assert_func(const char* file, int line, const char*, const char* expression)
{
    const char* name = strrchr(file, '/');
    Overlay_Log("stopped by an error in %s:%d: %s", name != nullptr ? name + 1 : file, line, expression);
    if (g_SdReady)
        fsdevCommitDevice("sdmc");
    abort();
}

void Log_Exit()
{
    if (g_SdReady)
        fsdevUnmountAll();
    if (g_FsReady)
        fsExit();
    g_FsReady = g_SdReady = false;
}
