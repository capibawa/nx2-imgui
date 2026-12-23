// runs a plugin on a pc, with a fake console

#define IMGUI_DEFINE_MATH_OPERATORS
#include "../check.h"
#include "overlay.cpp"
#include <functional>
#include <new>
#include <stdarg.h>
#include <stdio.h>
#include <string>
#include <vector>

// ---- fake console

static constexpr u64 HomePid = 9;

static struct
{
    u64        Ns;
    InputState In;
    bool       Handheld, GameInFront;
    u64        GamePid;
    bool       Blocked;
    Result     InitResult, PresentResult;
    bool       RouteBroken, BufferBusy;

    bool       ScreenOpen, Route, PreferHome;
    int        Inits, Presents;
    int        Width, Height, Index;
    std::vector<u32> Buffers[ScreenBufferCount], Shown;
    std::string Log;
    std::function<bool(u64 ms)> Script; // false ends the plugin
} g_Console;

u64 armGetSystemTick() { return g_Console.Ns += 1000; }
u64 armTicksToNs(u64 tick) { return tick; }
void armDCacheFlush(void*, size_t) {}
void svcSleepThread(s64 ns) { g_Console.Ns += ns; }
Result svcSignalEvent(Handle) { return 0; }
Result pluginRuntimeInitialize(Handle*) { return 0; }
void pluginRuntimeExit() {}

void Overlay_Log(const char* fmt, ...)
{
    char line[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    g_Console.Log += line;
    g_Console.Log += '\n';
}

void Log_SetName(const char*) {}
void Log_Exit() {}
RunningPrograms System_FindPrograms() { return { g_Console.GamePid, HomePid }; }
Result System_IsHandheld(bool* out) { *out = g_Console.Handheld; return 0; }
bool System_IsGameInFront() { return g_Console.GameInFront; }
Result Input_Init() { return 0; }
void Input_Exit() {}
void Input_Block(bool block) { g_Console.Blocked = block; }
InputState Input_Read()
{
    g_Overlay.StopRequested |= !g_Console.Script(g_Console.Ns / 1000000);
    return g_Console.In;
}

Result Screen_Open(int width, int height)
{
    g_Console.Inits++;
    if (R_FAILED(g_Console.InitResult))
        return g_Console.InitResult;
    for (auto& buffer : g_Console.Buffers)
        buffer.assign(width * height, 0);
    g_Console.Width = width;
    g_Console.Height = height;
    g_Console.Index = 0;
    g_Console.ScreenOpen = true;
    return 0;
}
void Screen_Close() { g_Console.ScreenOpen = g_Console.Route = false; }
bool Screen_GetBuffer(ScreenBuffer* out)
{
    *out = { g_Console.Buffers[g_Console.Index].data(), g_Console.Width, g_Console.Height, g_Console.Width, g_Console.Index };
    return !g_Console.BufferBusy;
}
Result Screen_Present()
{
    if (R_FAILED(g_Console.PresentResult))
        return g_Console.PresentResult;
    g_Console.Shown = g_Console.Buffers[g_Console.Index];
    g_Console.Presents++;
    g_Console.Index ^= 1;
    return 0;
}
Result Screen_Show(u64 behind_pid)
{
    g_Console.PreferHome = behind_pid == HomePid;
    g_Console.Route = !g_Console.RouteBroken;
    return g_Console.RouteBroken;
}
void Screen_Hide() { g_Console.Route = false; }

static constexpr u64 OpenCombo = HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Minus;

static void DrawMenu()
{
    ImGui::SetNextWindowPos(ImVec2(20, 100), ImGuiCond_Once);
    ImGui::Begin("menu", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    if (ImGui::Button("Stop the plugin"))
        Overlay_Stop();
    ImGui::Text("%.0f seconds", ImGui::GetTime());
    ImGui::End();
    ImGui::SetNextWindowPos(ImVec2(600, 20), ImGuiCond_Once);
    ImGui::ShowDemoWindow();
}

static void DrawHud()
{
    static int count;
    ImGui::SetNextWindowPos(ImVec2(8, 8));
    ImGui::Begin("hud", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs);
    ImGui::Text("%d", count++);
    ImGui::End();
}

static void RunPlugin(std::function<bool(u64 ms)> script, bool hud = false)
{
    g_Console = {};
    g_Console.GameInFront = true;
    g_Console.GamePid = 100;
    g_Console.Script = std::move(script);
    new (&g_Overlay) Overlay();
    Overlay_Run({ "test", OpenCombo, DrawMenu, hud ? DrawHud : nullptr, 500 });
    if (ImGui::GetCurrentContext() != nullptr)
        ImGui::DestroyContext();
}

// ---- plugin

static void TestOpenAndClose()
{
    bool untouched = true, opened = false, held_back = false, passed = false, blocked_until_release = false, released = false, clean = false;
    int idle_presents = 0;
    RunPlugin([&](u64 ms)
    {
        g_Console.In.Buttons = 0;
        if (ms < 200)
        {
            untouched &= g_Console.Inits == 0 && g_Console.Log.empty();
            return true;
        }
        if (ms < 400)
        {
            g_Console.In.Buttons = OpenCombo;
            if (ms > 300)
            {
                opened = g_Console.Route && g_Console.Blocked && !g_Console.PreferHome;
                held_back = !ImGui::IsKeyDown(ImGuiKey_GamepadL2);
                // the corner has nothing on it, so the game has to show through
                clean = g_Console.Shown[g_Console.Shown.size() - 1 - 1280] == 0 && g_Console.Shown[0] == 0;
            }
        }
        else if (ms < 600)
        {
            g_Console.In.Buttons = ms < 450 ? 0 : (u64)HidNpadButton_ZL;
            if (ms > 550)
                passed = ImGui::IsKeyDown(ImGuiKey_GamepadL2);
        }
        else if (ms < 5000)
        {
            if (ms > 2500 && idle_presents == 0)
                idle_presents = -g_Console.Presents;
        }
        else if (ms < 5300)
        {
            if (idle_presents < 0)
                idle_presents += g_Console.Presents;
            g_Console.In.Buttons = OpenCombo;
            if (ms > 5200)
                blocked_until_release = !g_Console.Route && !g_Console.ScreenOpen && g_Console.Blocked;
        }
        else if (ms > 5400)
        {
            released = !g_Console.Blocked;
            return false;
        }
        return true;
    });
    Check(untouched, "the screen and the sd card aren't used before the overlay is opened");
    Check(opened, "the combo opens the overlay and takes the input from the game");
    Check(clean, "the game shows through where nothing is drawn");
    Check(held_back, "imgui doesn't get the combo");
    Check(passed, "imgui gets the buttons after that");
    Check(idle_presents <= 6, "nothing is drawn while nothing changes");
    Check(blocked_until_release, "the game doesn't get the buttons that closed the overlay");
    Check(released, "the game gets the input back once they are released");
}

// opens the overlay, does something at one second, and returns true if it closed right away and gave the input back
static bool ClosesAfter(std::function<void()> action)
{
    bool was_open = false, closed = false;
    RunPlugin([&](u64 ms)
    {
        g_Console.In.Buttons = ms > 100 && ms < 200 ? (u64)OpenCombo : 0;
        if (ms < 1000)
            was_open = g_Console.Route;
        else
            action();
        if (ms > 2200)
            closed = !g_Console.ScreenOpen && !g_Console.Blocked;
        return ms <= 2200;
    });
    return was_open && closed;
}

static void TestSystem()
{
    Check(ClosesAfter([] { g_Console.In.Home = true; g_Console.In.Buttons = HidNpadButton_A; }), "home closes it and gives the input back, even with a button held");
    Check(ClosesAfter([] { g_Console.In.Power = true; }), "power closes it");
    Check(ClosesAfter([] { g_Console.GamePid = 200; }), "a new game closes it");
    Check(ClosesAfter([] { g_Console.Handheld = true; }), "undocking closes it");
    Check(ClosesAfter([] { g_Console.PresentResult = 1; g_Console.In.Buttons = HidNpadButton_A; }) == false, "a held button keeps the input blocked");
    Check(ClosesAfter([] { g_Console.PresentResult = 1; g_Console.In.StickL.x = JOYSTICK_MAX; }), "a screen that stopped working closes it");

    bool hidden = false, back = false;
    RunPlugin([&](u64 ms)
    {
        g_Console.In.Buttons = ms > 100 && ms < 200 ? (u64)OpenCombo : 0;
        g_Console.In.Capture = ms > 1000 && ms < 1100;
        if (ms > 1200 && ms < 1400)
            hidden = !g_Console.Route && g_Console.Blocked;
        if (ms > 1800)
            back = g_Console.Route;
        return ms < 2000;
    });
    Check(hidden && back, "it hides for a moment for screenshots");

    bool blocked = false;
    RunPlugin([&](u64 ms)
    {
        g_Console.InitResult = 1;
        g_Console.In.Buttons = ms > 100 && ms < 200 ? (u64)OpenCombo : 0;
        blocked |= g_Console.Blocked;
        return ms < 1000;
    });
    Check(!blocked && g_Console.Inits == 1 && g_Console.Log.find("can't open the overlay") != std::string::npos, "without a screen, it logs why and leaves the input alone");

    RunPlugin([&](u64 ms)
    {
        g_Console.RouteBroken = true;
        g_Console.In.Buttons = ms > 100 && ms < 200 ? (u64)OpenCombo : 0;
        return ms < 1000;
    });
    Check(!g_Console.ScreenOpen && !g_Console.Blocked && g_Console.Log.find("doesn't show the layer") != std::string::npos, "it closes when the system doesn't show it");

    bool prefer_home = false;
    RunPlugin([&](u64 ms)
    {
        g_Console.GameInFront = false;
        g_Console.In.Buttons = ms > 100 && ms < 200 ? (u64)OpenCombo : 0;
        prefer_home |= g_Console.Route && g_Console.PreferHome;
        return ms < 1000;
    });
    Check(prefer_home, "over the home menu, the game stays hidden");

    // tap down the left side of the window until the button is hit
    u64 stopped_at = 0;
    RunPlugin([&](u64 ms)
    {
        g_Console.In.Buttons = ms > 100 && ms < 200 ? (u64)OpenCombo : 0;
        const u64 tap = ms > 1000 ? (ms - 1000) / 200 : 0;
        g_Console.In.Touching = ms > 1000 && (ms - 1000) % 200 < 100;
        g_Console.In.TouchX = 60;
        g_Console.In.TouchY = 60 + tap * 12;
        stopped_at = ms;
        return ms < 5000;
    });
    Check(stopped_at < 5000 && !g_Console.ScreenOpen && !g_Console.Blocked, "the stop button ends the plugin and leaves nothing behind");
}

// ---- hud

struct HudRun
{
    bool Shown, Blocked;
};

// does something from 5 seconds on, and tells what is on screen at some point
static HudRun HudAt(u64 at, std::function<void(u64 ms)> action)
{
    HudRun result = {};
    RunPlugin([&](u64 ms)
    {
        g_Console.In = {};
        if (ms >= 5000)
            action(ms);
        result.Blocked |= g_Console.Blocked;
        result.Shown = g_Console.Route;
        return ms < at;
    }, true);
    result.Blocked |= g_Console.Blocked;
    return result;
}

static void TestHud()
{
    HudRun run = HudAt(4900, [](u64) {});
    Check(run.Shown && !run.Blocked, "the hud shows over a game, and the game keeps its input");
    Check(g_Console.Presents > 0 && g_Console.Presents < 8, "it only draws twice a second");
    Check(!HudAt(9000, [](u64) { g_Console.GameInFront = false; }).Shown, "it hides behind the home menu and the lock screen");
    Check(!HudAt(9000, [](u64) { g_Console.GamePid = 0; }).Shown, "it hides when the game ends");

    const auto home = [](u64 ms, u64 length) { g_Console.In.Home = ms < 5000 + length; };
    Check(!HudAt(5200, [&](u64 ms) { home(ms, 100); }).Shown, "home hides it right away");
    Check(HudAt(9000, [&](u64 ms) { home(ms, 100); }).Shown, "it comes back in the game");
    Check(!HudAt(15000, [&](u64 ms) { home(ms, 800); }).Shown, "it stays away while quick settings are open");
    Check(HudAt(15000, [&](u64 ms) { home(ms, 800); if (ms > 10000 && ms < 10100) g_Console.In.Buttons = HidNpadButton_B; }).Shown, "b closes them");
    Check(HudAt(15000, [&](u64 ms) { home(ms, 800); g_Console.In.Home |= ms > 10000 && ms < 10900; }).Shown, "home closes them, even held");
    const auto touch = [&](float x) { return [&home, x](u64 ms) { home(ms, 800); g_Console.In.Touching = ms > 10000 && ms < 10200; g_Console.In.TouchX = x; }; };
    Check(HudAt(15000, touch(300)).Shown, "a touch beside them closes them");
    Check(!HudAt(15000, touch(1000)).Shown, "a touch in them doesn't");
    Check(HudAt(20000, [&](u64 ms) { home(ms, 800); g_Console.In.Buttons = (ms > 10000 && ms < 10200) || (ms > 11000 && ms < 11200) ? (u64)OpenCombo : 0; }).Shown, "opening the overlay brings it back");

    run = HudAt(11000, [](u64 ms) { g_Console.Handheld = true; });
    Check(run.Shown && g_Console.Inits == 2, "it comes back after undocking");
    run = HudAt(12000, [](u64 ms) { g_Console.PresentResult = ms < 6000; });
    Check(run.Shown, "it comes back after the screen failed");
    RunPlugin([](u64 ms) { g_Console.InitResult = ms < 8000; return ms < 15000; }, true);
    Check(g_Console.Presents > 0 && g_Console.Inits <= 4 && g_Console.Log.find("can't open the overlay") == g_Console.Log.rfind("can't open the overlay"), "it tries again without a screen, slowly, and logs it once");

    Check(!HudAt(9000, [](u64) { Overlay_SetHudShown(false); }).Shown, "the plugin can turn it off");

    bool menu = false;
    run = HudAt(8000, [&](u64 ms)
    {
        g_Console.In.Buttons = (ms > 5100 && ms < 5300) || (ms > 6000 && ms < 6200) ? (u64)OpenCombo : 0;
        menu |= ms > 5500 && ms < 5900 && g_Console.Blocked && g_Console.Route;
    });
    Check(menu && run.Shown && !g_Console.Blocked && g_Console.Inits == 1, "the menu opens from the hud and goes back to it");
}

static void TestIdle()
{
    int passes = 0;
    RunPlugin([&](u64 ms)
    {
        // closed while it waits for a buffer
        g_Console.In.Buttons = (ms >= 100 && ms < 200) || (ms >= 1000 && ms < 1100) ? OpenCombo : 0;
        g_Console.BufferBusy = ms >= 980;
        passes += ms >= 2000;
        return ms < 3000;
    });
    Check(!g_Console.ScreenOpen && passes <= 31, "it rarely wakes up while it's closed");
}

int main()
{
    TestOpenAndClose();
    TestSystem();
    TestHud();
    TestIdle();
    return CheckResult();
}
