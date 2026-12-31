#include "system.h"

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
    if (R_SUCCEEDED(rc))
        *out = mode == ApmPerformanceMode_Normal;
    return rc;
}

Result System_IsLight(bool* out)
{
    Result rc = setsysInitialize();
    if (R_FAILED(rc))
        return rc;
    ColorSetId theme;
    rc = setsysGetColorSetId(&theme);
    setsysExit();
    if (R_SUCCEEDED(rc))
        *out = theme == ColorSetId_Light;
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

SystemFocus System_FindFocus()
{
    // the play log has an entry for each change of focus, and for sleep and wake
    static s32 next = 0;
    static bool in_front = true, asleep = false, seen_focus = false;
    static u32 sleeps = 0;
    const auto get = [] { return SystemFocus{ in_front && !asleep, seen_focus && !asleep, sleeps }; };
    if (R_FAILED(pdmqryInitialize()))
        return get();

    s32 total = 0, first = 0, last = -1;
    if (R_FAILED(pdmqryGetAvailablePlayEventRange(&total, &first, &last)))
    {
        pdmqryExit();
        return get();
    }
    if (total == 0)
        last = -1;
    static const s32 last_old = last; // what the console did before this started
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
                // going to sleep, waking up. it can sleep again before it's unlocked
                sleeps += state == 2 || (state == 3 && !asleep);
                asleep |= state == 2 || state == 3;
            }
            if (event.play_event_type != PdmPlayEventType_Applet)
                continue;
            const auto& applet = event.event_data.applet;
            // nothing gets the focus before the console is unlocked
            if (applet.event_type == PdmAppletEventType_InFocus)
            {
                asleep = false;
                seen_focus |= next - count + i > last_old;
            }
            if (applet.applet_id == AppletId_application && applet.event_type != PdmAppletEventType_Launch)
                in_front = applet.event_type == PdmAppletEventType_InFocus;
        }
    }
    pdmqryExit();
    return get();
}
