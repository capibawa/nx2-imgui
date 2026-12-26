// slows a game down, speeds it up or pauses it. the game asks the sdk for the time, and gets one that runs at another speed.
// only the game does: the sdk, its sound and our windows keep the real one.
// games compare it with nvn's time and with the pictures of the screen, so those have to follow

#include "imgui.h"
#include "nx2-imgui/links.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <algorithm>
#include <atomic>
#include <stdio.h>
#include <string.h>

static constexpr float MaxFrameSeconds = 0.2f; // longer ones would make the menu too slow to use

// each frame starts a new line where the last one ended, so the time never jumps when the speed changes.
// the game reads the time on many threads, and none of them may wait for another one here
struct Clock
{
    s64 (*GetReal)(); // the sdk's
    s64 PerSecond;

    struct Line { std::atomic<s64> Real, Game; std::atomic<double> Speed = 1; };
    Line             Lines[2]; // the game reads one while the other one changes
    std::atomic<u32> Current;
    std::atomic<s64> Last; // what the game got, 0 before it asks

    s64 GetTime(s64 real) const
    {
        while (true)
        {
            const u32 current = Current.load(std::memory_order_acquire);
            const Line& line = Lines[current % 2];
            const s64 start = line.Real.load(std::memory_order_relaxed), game = line.Game.load(std::memory_order_relaxed);
            const double speed = line.Speed.load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            if (Current.load(std::memory_order_relaxed) != current)
                continue;
            // some games wait for a time to come before they show the next frame. if the time stood still, that would take forever
            const s64 passed = real - start, slow = speed < 1 ? std::min(passed, PerSecond / 4) : passed;
            return game + (s64)(slow * speed) + (passed - slow);
        }
    }

    // for the game
    s64 Get()
    {
        const s64 time = GetTime(GetReal());
        // another thread can be a bit ahead when the speed changes
        s64 last = Last.load(std::memory_order_relaxed);
        while (last < time && !Last.compare_exchange_weak(last, time, std::memory_order_relaxed)) {}
        return std::max(last, time);
    }

    // for each picture
    void SetSpeed(double speed)
    {
        const s64 real = GetReal(), game = GetTime(real);
        const u32 next = Current.load(std::memory_order_relaxed) + 1;
        Line& line = Lines[next % 2];
        std::atomic_thread_fence(std::memory_order_release);
        line.Real.store(real, std::memory_order_relaxed);
        line.Game.store(game, std::memory_order_relaxed);
        line.Speed.store(speed, std::memory_order_relaxed);
        Current.store(next, std::memory_order_release);
    }
};

static Clock g_Tick, g_Steady;

static s64 GetTick() { return g_Tick.Get(); }
static s64 GetSteady() { return g_Steady.Get(); }

// the first one returns an object with only this number in it, which is the same for the caller
static Link g_Links[] =
{
    { "_ZN2nn2os13GetSystemTickEv", (void*)GetTick },
    { "_ZN2nn2os20GetSystemTickOrderedEv", (void*)GetTick },
    { "nnosGetSystemTick", (void*)GetTick },
    { "_ZNSt3__16chrono12steady_clock3nowEv", (void*)GetSteady }, // in ns
};

// the normal one is in the middle of the slider
static constexpr int Percents[] = { 10, 25, 50, 75, 100, 150, 200, 300, 400 }, Normal = 4;
static int  g_Speed = Normal;
static bool g_IsPaused, g_SlowFrames;

// some games hang if no time at all passes between two frames
static float GetSpeed() { return g_IsPaused ? 0.001f : Percents[g_Speed] / 100.0f; }

// ---- the game's nvn

struct NvnDevice;
struct NvnQueue;
struct NvnWindow;

// what the game would call without us
static struct
{
    void* (*DeviceGetProcAddress)(const NvnDevice*, const char* name);
    u64   (*DeviceGetTimestampInNanoseconds)(const NvnDevice*, const void* counter);
    u64   (*DeviceGetCurrentTimestampInNanoseconds)(const NvnDevice*);
    int   (*WindowGetPresentInterval)(const NvnWindow*);
    void  (*WindowSetPresentInterval)(NvnWindow*, int interval);
    void  (*QueuePresentTexture)(NvnQueue*, NvnWindow*, int index);
} g_Nvn;

// when the gpu was done, for example. if this was the real time, a game that was slowed down once would think that all its
// pictures are late, and stay at 30 fps
static u64 GetNvnTime(u64 ns) { return armTicksToNs(g_Tick.GetTime(armNsToTicks(ns))); }
static u64 OnDeviceGetTimestampInNanoseconds(const NvnDevice* device, const void* counter) { return GetNvnTime(g_Nvn.DeviceGetTimestampInNanoseconds(device, counter)); }
static u64 OnDeviceGetCurrentTimestampInNanoseconds(const NvnDevice* device) { return GetNvnTime(g_Nvn.DeviceGetCurrentTimestampInNanoseconds(device)); }

// at 200%, a game that wants two pictures of the screen for each of its own gets one
static int GetScreenInterval(int interval, float speed)
{
    static float left; // of the last ones, so that 150% is right on average. below 0 if they took too long
    if (speed <= 1 || interval == 0)
        return interval;
    left += interval / speed;
    const int real = std::max((int)left, 1);
    left = std::max(left - real, -1.0f);
    return real;
}

// many games move everything by the same amount in each frame, and don't ask for the time. for those, the frames have to be
// slower too. this can't make them faster than the screen
static void SlowFrame(int interval, float speed)
{
    static float normal = 1 / 60.0f; // seconds per picture of the screen, when nothing is changed
    static u64 next, last;
    const u64 now = armGetSystemTick();
    if (const float seconds = armTicksToNs(now - last) / 1e9f; speed == 1 && seconds < 0.05f)
        normal += (seconds / interval - normal) * 0.1f;
    next += (u64)(std::min(normal * interval / speed, MaxFrameSeconds) * armGetSystemTickFreq());
    if (g_SlowFrames && speed < 1 && next > now)
        svcSleepThread(armTicksToNs(next - now));
    else
        next = now;
    last = armGetSystemTick();
}

static void OnQueuePresentTexture(NvnQueue* queue, NvnWindow* window, int index)
{
    const float speed = GetSpeed();
    const int interval = g_Nvn.WindowGetPresentInterval(window), screen_interval = GetScreenInterval(interval, speed);
    SlowFrame(std::max(interval, 1), speed);
    g_Tick.SetSpeed(speed);
    // it may not work yet when the game starts
    if (g_Steady.Last != 0)
        g_Steady.SetSpeed(speed);
    // only for this picture. what the game wants can change, and it can ask for it
    if (screen_interval != interval)
        g_Nvn.WindowSetPresentInterval(window, screen_interval);
    g_Nvn.QueuePresentTexture(queue, window, index);
    if (screen_interval != interval)
        g_Nvn.WindowSetPresentInterval(window, interval);
}

static void* OnDeviceGetProcAddress(const NvnDevice* device, const char* name);

// the game gets ours instead of these. get finds other functions of nvn
template <typename F> static void* Replace(const char* name, void* function, F&& get)
{
    // ours needs these two
    if (strcmp(name, "nvnQueuePresentTexture") == 0)
    {
        g_Nvn.WindowGetPresentInterval = (decltype(g_Nvn.WindowGetPresentInterval))get("nvnWindowGetPresentInterval");
        g_Nvn.WindowSetPresentInterval = (decltype(g_Nvn.WindowSetPresentInterval))get("nvnWindowSetPresentInterval");
    }
#define REPLACE(nvn_name) \
    if (function != nullptr && strcmp(name, "nvn" #nvn_name) == 0) \
    { \
        g_Nvn.nvn_name = (decltype(g_Nvn.nvn_name))function; \
        return (void*)On##nvn_name; \
    }
    REPLACE(DeviceGetProcAddress)
    REPLACE(DeviceGetTimestampInNanoseconds)
    REPLACE(DeviceGetCurrentTimestampInNanoseconds)
    REPLACE(QueuePresentTexture)
#undef REPLACE
    return function;
}

static void* OnDeviceGetProcAddress(const NvnDevice* device, const char* name)
{
    const auto get = [&](const char* n) { return g_Nvn.DeviceGetProcAddress(device, n); };
    return Replace(name, get(name), get);
}

static void* OnBootstrapLoader(const char* name);
static Link g_BootstrapLoader = { "nvnBootstrapLoader", (void*)OnBootstrapLoader };

static void* OnBootstrapLoader(const char* name)
{
    const auto get = [](const char* n) { return ((decltype(OnBootstrapLoader)*)g_BootstrapLoader.Original)(n); };
    return Replace(name, get(name), get);
}

// ----

static void DrawHud()
{
    if (GetSpeed() == 1)
        return;
    // behind the menu, which shows it too
    BeginHud("Speed hud", 0, 0);
    if (g_IsPaused)
        ImGui::TextUnformatted("Paused");
    else
        ImGui::Text("Speed %d%%", Percents[g_Speed]);
    ImGui::End();
}

static void DrawMenu()
{
    static constexpr float width = 500, button_width = (width - Gap) / 2;
    ImGui::SetNextWindowPos(ImVec2(16, 16), ImGuiCond_Once);
    PushTheme();
    BeginWindow("Game Speed");
    char label[32];
    snprintf(label, sizeof(label), "%3d%%###speed", Percents[g_Speed]);
    ImGui::SetNextItemWidth(width - Gap - ImGui::CalcTextSize("100%").x);
    ImGui::SliderInt(label, &g_Speed, 0, IM_COUNTOF(Percents) - 1, "", ImGuiSliderFlags_NoInput);
    if (MainButton(g_IsPaused ? "Resume###pause" : "Pause###pause", ImVec2(button_width, 0)))
        g_IsPaused = !g_IsPaused;
    ImGui::SameLine();
    if (ImGui::Button("Normal speed", ImVec2(button_width, 0)))
    {
        g_Speed = Normal;
        g_IsPaused = false;
    }
    ImGui::Spacing();
    // its name and the hint are together as high as the box
    ThemeCheckbox("##frames", &g_SlowFrames);
    ImGui::SameLine();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - ImGui::GetStyle().FramePadding.y - 2); // letters are a bit below the middle
    ImGui::BeginGroup();
    ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 4);
    ImGui::TextUnformatted("Lower the frame rate too");
    SmallHint("For games that ignore the speed. Only below 100%.");
    ImGui::PopStyleVar();
    ImGui::EndGroup();
    if (ImGui::IsItemClicked())
        g_SlowFrames = !g_SlowFrames;
    if (g_Tick.Last == 0 && g_Steady.Last == 0)
    {
        ImGui::Spacing();
        ImGui::TextColored(ImColor(ErrorColor), "This game reads the time in an unknown way");
    }
    ImGui::End();
    PopTheme();
}

int main()
{
    g_Tick.GetReal = [] { return (s64)armGetSystemTick(); };
    g_Tick.PerSecond = armGetSystemTickFreq();
    g_Steady.GetReal = (s64 (*)())Links_Find("_ZNSt3__16chrono12steady_clock3nowEv");
    g_Steady.PerSecond = 1000000000;
    Links_Replace(g_Links, IM_COUNTOF(g_Links), false);
    Links_Replace(&g_BootstrapLoader, 1, true);
    return Overlay_Run({ .DrawMenu = DrawMenu, .DrawHud = DrawHud });
}
