// slows a game down, speeds it up or pauses it. the game asks the sdk for the time, and gets one that runs at another speed.
// only the game does: the sdk, its sound and our windows keep the real one

#include "imgui.h"
#include "nx2-imgui/links.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <algorithm>
#include <atomic>
#include <stdio.h>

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

    // for each frame
    void SetSpeed(double speed)
    {
        // some of the sdk's clocks don't work yet when the game starts
        if (Last.load(std::memory_order_relaxed) == 0)
            return;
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
    { "nnosGetSystemTick", (void*)GetTick },
    { "_ZNSt3__16chrono12steady_clock3nowEv", (void*)GetSteady }, // in ns
};

// the normal one is in the middle of the slider
static constexpr int Percents[] = { 10, 25, 50, 75, 100, 150, 200, 300, 400 }, Normal = 4;
static int  g_Speed = Normal;
static bool g_IsPaused, g_SlowFrames;

// some games hang if no time at all passes between two frames
static float GetSpeed() { return g_IsPaused ? 0.001f : Percents[g_Speed] / 100.0f; }

// many games move everything by the same amount in each frame, and don't ask for the time. for those, the frames have to be
// slower too. this can't make them faster, as they wait for the screen
static void SlowFrame(float speed)
{
    static float normal = 1 / 60.0f; // seconds per frame, when nothing is changed
    static u64 next, last_call;
    // the windows are drawn twice if one gets another size
    if (armTicksToNs(armGetSystemTick() - last_call) < 1000000)
        return;
    if (const float last = ImGui::GetIO().DeltaTime; speed == 1 && last < 0.05f)
        normal += (last - normal) * 0.1f;
    const u64 now = armGetSystemTick();
    if (g_SlowFrames && speed < 1)
    {
        next += (u64)(std::min(normal / speed, MaxFrameSeconds) * armGetSystemTickFreq());
        if (next > now)
            svcSleepThread(armTicksToNs(next - now));
        else
            next = now;
    }
    else
        next = now;
    last_call = armGetSystemTick();
}

static void DrawHud()
{
    // this runs for each frame, right before the game shows it
    const float speed = GetSpeed();
    SlowFrame(speed);
    g_Tick.SetSpeed(speed);
    g_Steady.SetSpeed(speed);
    if (speed == 1)
        return;
    // behind the menu, which shows it too
    ImGui::SetNextWindowPos(ImVec2(16, 16));
    ImGui::SetNextWindowBgAlpha(0.6f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8);
    ImGui::Begin("Speed hud", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing |
                                       ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleVar();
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
        ImGui::PushStyleColor(ImGuiCol_Text, ErrorColor);
        ImGui::TextUnformatted("This game reads the time in an unknown way");
        ImGui::PopStyleColor();
    }
    ImGui::End();
    PopTheme();
}

int main()
{
    g_Tick.GetReal = (s64 (*)())Links_Find(g_Links[0].Name);
    g_Tick.PerSecond = armGetSystemTickFreq();
    g_Steady.GetReal = (s64 (*)())Links_Find(g_Links[2].Name);
    g_Steady.PerSecond = 1000000000;
    Links_Replace(g_Links, IM_COUNTOF(g_Links), false);
    return Overlay_Run({ .DrawMenu = DrawMenu, .DrawHud = DrawHud, .HudIntervalMs = 1 });
}
