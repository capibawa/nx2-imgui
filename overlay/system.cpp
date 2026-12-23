#include "system.h"
#include "overlay.h"
#include <stdarg.h>
#include <stdio.h>

static const char* g_LogName;
static bool        g_FsReady, g_SdReady;

void Log_SetName(const char* name) { g_LogName = name; }

void Overlay_Log(const char* fmt, ...)
{
    static bool started;
    // not opened earlier, kaihen up to 20261201.1 can hang if a plugin does that while the console starts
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

// the performance mode is a different one when docked
Result System_IsHandheld(bool* out)
{
    // on the switch 1, keeping it open could stop games from starting
    Service apm;
    Result rc = smGetService(&apm, "apm");
    if (R_FAILED(rc))
        return rc;
    u32 mode = 0;
    rc = serviceDispatchOut(&apm, 1, mode);
    serviceClose(&apm);
    *out = mode == ApmPerformanceMode_Normal;
    return rc;
}

RunningPrograms System_FindPrograms()
{
    RunningPrograms found = {};
    if (R_FAILED(pmdmntInitialize()))
        return found;
    if (R_FAILED(pmdmntGetApplicationProcessId(&found.Game)))
        found.Game = 0;
    // on the switch 2, another program draws the home menu
    if (R_FAILED(pmdmntGetProcessId(&found.Home, 0x0400000000000072)) && R_FAILED(pmdmntGetProcessId(&found.Home, 0x0400000000001000)))
        found.Home = 0;
    pmdmntExit();
    return found;
}

bool System_IsGameInFront()
{
    // the play log has an entry for each change of focus, and for sleep and wake
    static s32 next = 0;
    static bool in_front = true, locked = false;
    if (R_FAILED(pdmqryInitialize()))
        return in_front && !locked;

    s32 total = 0, first = 0, last = -1;
    if (R_FAILED(pdmqryGetAvailablePlayEventRange(&total, &first, &last)) || total == 0)
        last = -1;
    if (next < last - 63)
        next = last - 63;
    if (next < first)
        next = first;
    while (next <= last)
    {
        PdmPlayEvent events[16];
        s32 count = 0;
        if (R_FAILED(pdmqryQueryPlayEvent(next, events, 16, &count)) || count <= 0)
            break;
        next += count;
        for (s32 i = 0; i < count; i++)
        {
            const PdmPlayEvent& event = events[i];
            if (event.play_event_type == PdmPlayEventType_PowerStateChange)
            {
                const u8 state = event.event_data.power_state_change.value;
                locked |= state == 2 || state == 3; // going to sleep, waking up
            }
            if (event.play_event_type != PdmPlayEventType_Applet)
                continue;
            const auto& applet = event.event_data.applet;
            // nothing gets the focus before the console is unlocked
            if (applet.event_type == PdmAppletEventType_InFocus)
                locked = false;
            if (applet.applet_id == AppletId_application && applet.event_type != PdmAppletEventType_Launch)
                in_front = applet.event_type == PdmAppletEventType_InFocus;
        }
    }
    pdmqryExit();
    return in_front && !locked;
}
