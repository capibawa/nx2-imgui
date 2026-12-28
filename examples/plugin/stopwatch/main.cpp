// a stopwatch that a button combination starts, stops and clears during a game, without opening the menu

#include "imgui.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"

// the game gets these too, a plugin can't prevent that. so take some that are hardly ever pressed together
static constexpr u64 Combination = HidNpadButton_L | HidNpadButton_R | HidNpadButton_Down;
static constexpr s64 PollNs = 10000000; // 10 ms
static constexpr u64 MinUpCount = 3; // until it counts again. a single read can fail, and a finger can slip

struct Stopwatch
{
    u64 StartedAt, StoppedAt; // in ticks, 0 for not yet
};

static Mutex     g_Lock;
static Stopwatch g_Stopwatch; // needs the lock, two threads use it
static Result    g_Error;     // then the combination doesn't work

static Stopwatch GetStopwatch()
{
    mutexLock(&g_Lock);
    const Stopwatch stopwatch = g_Stopwatch;
    mutexUnlock(&g_Lock);
    return stopwatch;
}

// start, stop, clear
static void NextStep()
{
    mutexLock(&g_Lock);
    if (g_Stopwatch.StartedAt == 0)
        g_Stopwatch.StartedAt = armGetSystemTick();
    else if (g_Stopwatch.StoppedAt == 0)
        g_Stopwatch.StoppedAt = armGetSystemTick();
    else
        g_Stopwatch = {};
    mutexUnlock(&g_Lock);
}

// all on one controller, and not a part by each player. others can be down too, the game needs them
static bool IsCombinationDown()
{
    for (int i = 0; i <= 8; i++)
    {
        HidNpadCommonState pad;
        // covers every kind of controller
        if (hidGetNpadStatesSystemExt(i < 8 ? (HidNpadIdType)i : HidNpadIdType_Handheld, &pad, 1) == 1 &&
            (pad.attributes & HidNpadAttribute_IsConnected) != 0 && (pad.buttons & Combination) == Combination)
            return true;
    }
    return false;
}

// DrawHud would miss short presses, and isn't called for a while after home
static void WatchButtons(void*)
{
    u64 up_count = 0;
    while (true)
    {
        if (!IsCombinationDown())
            up_count++;
        else
        {
            if (up_count >= MinUpCount)
                NextStep();
            up_count = 0;
        }
        svcSleepThread(PollNs);
    }
}

static Result StartThread()
{
    if (const Result rc = hidInitialize(); R_FAILED(rc))
        return rc;
    // kaihen and all plugins share this setting. with less than this, kaihen misses buttons
    padConfigureInput(8, HidNpadStyleSet_NpadStandard | HidNpadStyleTag_NpadSystemExt);
    static Thread thread;
    const Result rc = threadCreate(&thread, WatchButtons, nullptr, nullptr, 0x4000, 0x2C, -2);
    return R_SUCCEEDED(rc) ? threadStart(&thread) : rc;
}

// not in main, the console can still be starting. DrawHud is called in the first game, also if the menu was never open
static void Start()
{
    static bool was_started;
    if (was_started)
        return;
    was_started = true;
    g_Error = StartThread();
    if (R_FAILED(g_Error))
        Overlay_Log("can't read controllers: 0x%x", g_Error);
}

static void DrawTime(const Stopwatch& stopwatch)
{
    const u64 end = stopwatch.StartedAt == 0 || stopwatch.StoppedAt != 0 ? stopwatch.StoppedAt : armGetSystemTick();
    const u64 tenths = armTicksToNs(end - stopwatch.StartedAt) / 100000000;
    const u64 seconds = tenths / 10, minutes = seconds / 60, hours = minutes / 60;
    if (hours == 0)
        ImGui::Text("%lu:%02lu.%lu", minutes, seconds % 60, tenths % 10);
    else
        ImGui::Text("%lu:%02lu:%02lu.%lu", hours, minutes % 60, seconds % 60, tenths % 10);
}

static void DrawHud()
{
    Start();
    const Stopwatch stopwatch = GetStopwatch();
    // the hud stays on without a window. after Overlay_SetHudShown it could take seconds until the time is on screen
    if (stopwatch.StartedAt == 0)
        return;
    Theme::BeginHud("Stopwatch hud", 1, 1);
    DrawTime(stopwatch);
    Theme::EndHud();
}

static void DrawCombination()
{
    ImGui::TextDisabled("or press");
    ImGui::SameLine();
    Theme::KeyIcon(ImGuiKey_GamepadL1);
    ImGui::SameLine(0, 6);
    ImGui::TextDisabled("+");
    ImGui::SameLine(0, 6);
    Theme::KeyIcon(ImGuiKey_GamepadR1);
    ImGui::SameLine(0, 6);
    ImGui::TextDisabled("+");
    ImGui::SameLine(0, 6);
    Theme::KeyIcon(ImGuiKey_GamepadDpadDown);
}

static void DrawMenu()
{
    Start();
    const Stopwatch stopwatch = GetStopwatch();
    Theme::BeginWindow("Stopwatch");
    Theme::AlignFirstText();
    ImGui::PushFont(nullptr, 48);
    DrawTime(stopwatch);
    ImGui::PopFont();
    // ### makes it the same button with each name, so it keeps the focus
    if (Theme::MainButton(stopwatch.StartedAt == 0 ? "Start###step" : stopwatch.StoppedAt == 0 ? "Stop###step" : "Clear###step", ImVec2(100, 0)))
        NextStep();
    ImGui::SameLine();
    if (R_SUCCEEDED(g_Error))
        DrawCombination();
    else
        Theme::TextColored(Theme::ErrorColor, "Can't read controllers: 0x%x", g_Error);
    Theme::EndWindow();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-stopwatch";
    info.Title = "Stopwatch";
    info.OnDrawMenu = DrawMenu;
    info.OnDrawHud = DrawHud;
    info.HudIntervalMs = 33; // the overlay doesn't ask more often, and only draws when the time looks different
    return Overlay_Run(info);
}
