#include "../common/input.h"
#include "mouse.h"
#include "system.h"
#include "../plugin/log.h"
#include <initializer_list>
#include <utility>

static constexpr int MaxPrograms = 32;
static constexpr float ScreenWidth = 1280, ScreenHeight = 720; // everything here is in this
static constexpr s32 TouchWidth = 1920, TouchHeight = 1080;

static u64 g_Blocked[MaxPrograms];
static bool g_IsTaken[MaxPrograms]; // some don't use hid, those fail
static int g_BlockedCount;

static Result g_ChatResult, g_TouchResult;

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

// where the switch 2 keeps the c button. not in libounce, but it looks like the home button
static const HidHomeButtonLifo& GetChat()
{
    static constexpr size_t offset = 0x3E000;
    static_assert(offset >= offsetof(HidSharedMemory, unk_x3C220) && offset + sizeof(HidHomeButtonLifo) <= sizeof(HidSharedMemory));
    return *(const HidHomeButtonLifo*)((const u8*)hidGetSharedmemAddr() + offset);
}

static Result ActivateChatButton()
{
    const u64 aruid = appletGetAppletResourceUserId();
    return serviceDispatchIn(hidsysGetServiceSession(), 181, aruid, .in_send_pid = true);
}

static bool HasChat()
{
    return __atomic_load_n(&GetChat().header.buffer_count, __ATOMIC_ACQUIRE) == sizeof(GetChat().storage) / sizeof(GetChat().storage[0]);
}

void Input_LogProblems()
{
    if (R_FAILED(g_TouchResult))
        Overlay_Log("touches may be in the wrong place: 0x%x", g_TouchResult);
    if (R_FAILED(g_ChatResult) || !HasChat())
        Overlay_Log("holding c may not work. 0x%x, %s", g_ChatResult, HasChat() ? "found" : "this firmware keeps it somewhere else");
}

static bool IsChatDown()
{
    if (!HasChat())
        return false;
    // the header doesn't say which sample is the newest, so all have to agree
    for (const auto& sample : GetChat().storage)
        if ((__atomic_load_n(&sample.state.buttons, __ATOMIC_ACQUIRE) & 1) == 0)
            return false;
    return true;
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
    if (R_FAILED(rc))
    {
        Input_Exit();
        return rc;
    }
    g_TouchResult = hidSetTouchScreenOutputRanges(TouchWidth, TouchHeight);
    hidInitializeTouchScreen();
    g_ChatResult = ActivateChatButton();
    return 0;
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
        Input_Add(in, pad.buttons, pad.analog_stick_l, pad.analog_stick_r);
    }

    HidTouchScreenState touch;
    if (hidGetTouchScreenStates(&touch, 1) == 1 && touch.count > 0)
    {
        in.Touching = true;
        in.TouchX = touch.touches[0].x * (ScreenWidth / TouchWidth);
        in.TouchY = touch.touches[0].y * (ScreenHeight / TouchHeight);
    }

    HidHomeButtonState home;
    HidSleepButtonState power;
    HidCaptureButtonState capture;
    in.Home = hidGetHomeButtonStates(&home, 1) == 1 && home.buttons != 0;
    in.Power = hidGetSleepButtonStates(&power, 1) == 1 && power.buttons != 0;
    in.Capture = hidGetCaptureButtonStates(&capture, 1) == 1 && capture.buttons != 0;
    in.Chat = IsChatDown();
    Mouse_Read(in);
    return in;
}

// hidsysEnableAppletToGetInput for another program, 0 is this one. fails if it doesn't use hid
static Result AllowInput(u64 pid, bool allow)
{
    const struct { u64 Allow, Pid; } in = { allow, pid };
    return serviceDispatchIn(hidsysGetServiceSession(), 503, in);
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
    {
        FindPrograms();
        // other programs without an applet, like hen and its plugins, can have changed it for all of them
        g_TouchResult = hidSetTouchScreenOutputRanges(TouchWidth, TouchHeight);
    }
    for (int i = 0; i < g_BlockedCount; i++)
    {
        const Result rc = AllowInput(g_Blocked[i], !block);
        if (block)
            g_IsTaken[i] |= R_SUCCEEDED(rc);
        else if (std::exchange(g_IsTaken[i], false) && R_FAILED(rc))
            Overlay_Log("can't give the input back to program %lu: 0x%x. it may have ended", g_Blocked[i], rc);
    }
    if (block)
    {
        (void)AllowInput(0, true);
        Mouse_Start();
    }
    else
    {
        g_BlockedCount = 0;
        Mouse_Stop();
    }
}
