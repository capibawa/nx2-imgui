#include "log.h"
#include <stdarg.h>
#include <stdio.h>

static const char* g_LogName;
static bool        g_FsReady, g_SdReady;

void Log_SetName(const char* name) { g_LogName = name; }

void Overlay_Log(const char* fmt, ...)
{
    static bool started;
    g_FsReady = g_FsReady || R_SUCCEEDED(fsInitialize());
    g_SdReady = g_SdReady || (g_FsReady && R_SUCCEEDED(fsdevMountSdmc()));
    if (!g_SdReady)
        return;
    char path[128];
    snprintf(path, sizeof(path), "sdmc:/kaihen/%s.log", g_LogName);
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
