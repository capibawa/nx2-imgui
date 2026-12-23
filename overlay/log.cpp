#include "log.h"
#include <stdarg.h>
#include <stdio.h>
#include <sys/stat.h>

static const char* g_LogName;
static bool        g_FsReady, g_SdReady;

void Log_SetName(const char* name) { g_LogName = name; }

bool Log_GetPath(char* out, size_t size, const char* format)
{
    g_FsReady = g_FsReady || R_SUCCEEDED(fsInitialize());
    g_SdReady = g_SdReady || (g_FsReady && R_SUCCEEDED(fsdevMountSdmc()));
    snprintf(out, size, format, g_LogName);
    return g_SdReady;
}

void Overlay_Log(const char* fmt, ...)
{
    static bool started;
    char path[128];
    if (!Log_GetPath(path, sizeof(path), "sdmc:/logs/%s.log"))
        return;
    if (!started)
        mkdir("sdmc:/logs", 0777);
    FILE* f = fopen(path, started ? "a" : "w");
    if (f == nullptr)
        return;
    started = true;
    fprintf(f, "%8.2f ", armTicksToNs(armGetSystemTick()) / 1e9);
    va_list args;
    va_start(args, fmt);
    vfprintf(f, fmt, args);
    va_end(args);
    fputc('\n', f);
    fclose(f);
}

void Log_Exit()
{
    if (g_SdReady)
        fsdevUnmountAll();
    if (g_FsReady)
        fsExit();
    g_FsReady = g_SdReady = false;
}
