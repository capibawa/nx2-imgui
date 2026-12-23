#include "input.h"
#include "system.h"
#include "overlay.h"
#include <initializer_list>

static constexpr int MaxPrograms = 32;

static u64 g_Blocked[MaxPrograms];
static int g_BlockedCount;

static Result InitPads()
{
    // kaihen and its plugins share these, so don't ask for less than kaihen does. see libkaihen's PLUGINS.md
    static constexpr HidNpadIdType ids[] =
    {
        HidNpadIdType_No1, HidNpadIdType_No2, HidNpadIdType_No3, HidNpadIdType_No4, HidNpadIdType_No5,
        HidNpadIdType_No6, HidNpadIdType_No7, HidNpadIdType_No8, HidNpadIdType_Handheld,
    };
    Result rc = hidActivateNpadWithRevision(5);
    if (R_SUCCEEDED(rc))
        rc = hidSetSupportedNpadStyleSet(HidNpadStyleSet_NpadStandard | HidNpadStyleTag_NpadSystemExt);
    if (R_SUCCEEDED(rc))
        rc = hidSetSupportedNpadIdType(ids, sizeof(ids) / sizeof(ids[0]));
    return rc;
}

static Result InitSystemButtons()
{
    Result rc = hidsysActivateHomeButton();
    if (R_SUCCEEDED(rc))
        rc = hidsysActivateSleepButton();
    if (R_SUCCEEDED(rc))
        rc = hidsysActivateCaptureButton();
    return rc;
}

Result Input_Init()
{
    Result rc = hidInitialize();
    if (R_FAILED(rc))
        return rc;
    rc = hidsysInitialize();
    if (R_SUCCEEDED(rc))
        rc = InitPads();
    if (R_SUCCEEDED(rc))
        rc = InitSystemButtons();
    if (R_SUCCEEDED(rc))
        hidInitializeTouchScreen();
    else
        Input_Exit();
    return rc;
}

void Input_Exit()
{
    hidsysExit();
    hidExit();
}

InputState Input_Read()
{
    InputState in = {};
    for (HidNpadIdType id : { HidNpadIdType_No1, HidNpadIdType_Handheld })
    {
        // covers every kind of controller
        HidNpadCommonState pad;
        if (hidGetNpadStatesSystemExt(id, &pad, 1) != 1 || (pad.attributes & HidNpadAttribute_IsConnected) == 0)
            continue;
        in.Buttons |= pad.buttons;
        in.StickL = { in.StickL.x + pad.analog_stick_l.x, in.StickL.y + pad.analog_stick_l.y };
        in.StickR = { in.StickR.x + pad.analog_stick_r.x, in.StickR.y + pad.analog_stick_r.y };
    }

    HidTouchScreenState touch;
    if (hidGetTouchScreenStates(&touch, 1) == 1 && touch.count > 0)
    {
        // hid reports 1280x720 or 1920x1080 and doesn't say which
        static bool full_hd;
        const HidTouchState& finger = touch.touches[0];
        full_hd |= finger.x >= 1280 || finger.y >= 720;
        const float scale = full_hd ? 1.0f / 1.5f : 1.0f;
        in.Touching = true;
        in.TouchX = finger.x * scale;
        in.TouchY = finger.y * scale;
    }

    HidHomeButtonState home;
    HidSleepButtonState power;
    HidCaptureButtonState capture;
    in.Home = hidGetHomeButtonStates(&home, 1) == 1 && home.buttons != 0;
    in.Power = hidGetSleepButtonStates(&power, 1) == 1 && power.buttons != 0;
    in.Capture = hidGetCaptureButtonStates(&capture, 1) == 1 && capture.buttons != 0;
    return in;
}

// hidsysEnableAppletToGetInput for another program, 0 is this one. fails if it doesn't use hid
static void AllowInput(u64 pid, bool allow)
{
    const struct { u64 Allow, Pid; } in = { allow, pid };
    (void)serviceDispatchIn(hidsysGetServiceSession(), 503, in);
}

static void FindPrograms()
{
    if (const Result rc = pmdmntInitialize(); R_FAILED(rc))
    {
        Overlay_Log("can't take the input from the game: 0x%x", rc);
        return;
    }
    if (R_SUCCEEDED(pmdmntGetApplicationProcessId(&g_Blocked[0])))
        g_BlockedCount = 1;
    // the home menu and the applets of the switch 2 and the switch 1
    for (const u64 base : { 0x0400000000001000, 0x0100000000001000 })
        for (u64 id = base; id < base + 0x43 && g_BlockedCount < MaxPrograms; id++)
            g_BlockedCount += R_SUCCEEDED(pmdmntGetProcessId(&g_Blocked[g_BlockedCount], id));
    pmdmntExit();
}

void Input_Block(bool block)
{
    if (block && g_BlockedCount == 0)
        FindPrograms();
    for (int i = 0; i < g_BlockedCount; i++)
        AllowInput(g_Blocked[i], !block);
    if (block)
        AllowInput(0, true);
    else
        g_BlockedCount = 0;
}
