// shows the frame rate and cpu load of the game

#include "game_stats.h"
#include "imgui.h"
#include "overlay.h"

static constexpr u32 IntervalMs = 500;

static bool g_ShowCpu = true;

static const GameStats& GetStats()
{
    // while the menu is open, the hud is drawn at 60 hz
    static GameStats stats;
    static u64 read_at;
    const u64 now = armTicksToNs(armGetSystemTick()) / 1000000;
    if (now >= read_at)
    {
        stats = GameStats_Read(Overlay_GetStatus().GamePid);
        read_at = now + IntervalMs / 2;
    }
    return stats;
}

static void DrawHud()
{
    const GameStats& stats = GetStats();
    ImGui::SetNextWindowPos(ImVec2(8, 8));
    ImGui::SetNextWindowBgAlpha(0.6f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 4));
    ImGui::Begin("fps", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_AlwaysAutoResize);
    switch (stats.State)
    {
    case GameStatsState_Ok:       ImGui::Text("%3u FPS  %5.1f ms", stats.Fps, stats.FrameMs); break;
    case GameStatsState_NoAccess: ImGui::Text("No FPS: kaiHEN's attach module isn't in this game"); break;
    case GameStatsState_NoData:   ImGui::Text("No FPS: this kaiHEN doesn't count frames"); break;
    case GameStatsState_NoFrames: ImGui::Text("Waiting for the game"); break;
    }
    if (g_ShowCpu && stats.CoreCount > 0)
    {
        ImGui::Text("CPU");
        for (int i = 0; i < stats.CoreCount; i++)
        {
            ImGui::SameLine();
            ImGui::Text("%3u", stats.CoreLoad[i]);
        }
        ImGui::SameLine();
        ImGui::Text("%%");
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

static void DrawMenu()
{
    ImGui::SetNextWindowPos(ImVec2(20, 100), ImGuiCond_Once);
    if (ImGui::Begin("FPS overlay", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        bool shown = Overlay_IsHudShown();
        if (ImGui::Checkbox("Show FPS", &shown))
            Overlay_SetHudShown(shown);
        ImGui::BeginDisabled(!shown);
        ImGui::Checkbox("Show CPU load", &g_ShowCpu);
        ImGui::EndDisabled();
        ImGui::Text("Close: ZL + ZR + -");
    }
    ImGui::End();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-fps";
    info.MenuCombo = HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Minus;
    info.DrawMenu = DrawMenu;
    info.DrawHud = DrawHud;
    info.HudIntervalMs = IntervalMs;
    return Overlay_Run(info);
}
