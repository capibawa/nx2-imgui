// shows the frame rate of the game, and how busy and warm the console is

#include "hud.h"
#include "overlay.h"
#include "theme.h"
#include <stdio.h>

static constexpr u32   IntervalMs = 500, SaveDelayMs = 500;
static constexpr float MenuWidth = 480, ControlWidth = 216; // moves the slider by 2 per percent

static Settings g_Settings, g_Saved;
static bool     g_CanSave;
static HudData  g_Data;
static Result   g_SamplerError;

static u64 NowMs() { return armTicksToNs(armGetSystemTick()) / 1000000; }

static void LoadSettings()
{
    static bool loaded;
    if (loaded)
        return;
    loaded = true;
    char text[1024];
    g_CanSave = Overlay_LoadSettings(text, sizeof(text));
    g_Settings = g_Saved = Settings_Parse(text);
    Overlay_SetHudShown(g_Settings.Shown);
}

static void SaveSettings()
{
    static Settings last;
    static u64 changed_at;
    const u64 now = NowMs();
    if (!(g_Settings == last))
        changed_at = now;
    last = g_Settings;
    // not while a slider moves. with a controller it can stay active until the menu closes
    if (!g_CanSave || g_Settings == g_Saved || (ImGui::IsAnyItemActive() && now < changed_at + SaveDelayMs))
        return;
    char text[1024];
    Settings_Format(g_Settings, text, sizeof(text));
    g_CanSave = Overlay_SaveSettings(text);
    g_Saved = g_Settings;
}

static void LogError(const char* what, Result error, Result* last)
{
    if (R_FAILED(error) && error != *last)
        Overlay_Log("can't read %s: 0x%x", what, error);
    *last = error;
}

static void UpdateData()
{
    static u64 known_pid, read_at;
    const u64 pid = Overlay_GetStatus().GamePid;
    const u64 now = NowMs();
    // while the menu is open, the hud is drawn at 60 hz
    if (pid == known_pid && now < read_at)
        return;
    known_pid = pid;
    read_at = now + IntervalMs * 9 / 10;

    Sampler_Get(pid, &g_Data.Game);
    g_Data.Summary = g_Data.Game.Times.Summarize();
    g_Data.System = System_Get(g_Settings.GpuLoad, g_Settings.Temperature != Temperature_Off || g_Settings.Battery);

    static Result sampler_error, game_error, gpu_error, temp_error, battery_error;
    LogError("every frame", g_SamplerError, &sampler_error);
    LogError("the game", g_Data.Game.Stats.Error, &game_error);
    LogError("the load of the gpu", g_Data.System.GpuError, &gpu_error);
    LogError("the temperatures", g_Data.System.TempError, &temp_error);
    LogError("the battery", g_Data.System.BatteryError, &battery_error);
}

static void DrawHud()
{
    LoadSettings();
    SaveSettings();
    if (!g_Settings.Shown)
        return;
    UpdateData();
    Hud_Draw(g_Settings, g_Data);
}

// a row with the name on the left and space for its control on the right. true if the name was tapped
static bool BeginSetting(const char* name, float control_width)
{
    const ImVec2 start = ImGui::GetCursorPos();
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    const bool tapped = ImGui::InvisibleButton(name, ImVec2(MenuWidth - control_width, ControlHeight));
    ImGui::PopItemFlag();
    ImGui::SetCursorPos(start);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(name);
    ImGui::SameLine(start.x + MenuWidth - control_width);
    ImGui::SetNextItemWidth(control_width);
    return tapped;
}

// draws a line in the middle of the space below it
static void EndSetting()
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    DrawLine(ImVec2(pos.x, pos.y - ImGui::GetStyle().ItemSpacing.y / 2 - GetPixelSize()), MenuWidth);
}

static void DrawSwitch(const char* name, const char* id, int* value)
{
    if (BeginSetting(name, ControlHeight))
        *value = !*value;
    ImGui::CheckboxFlags(id, value, 1);
    EndSetting();
}

static void DrawChoice(const char* name, const char* id, int* value, const char* choices)
{
    BeginSetting(name, ControlWidth);
    ImGui::Combo(id, value, choices);
    EndSetting();
}

static void DrawSettings(Settings& s)
{
    DrawSwitch("Show", "##shown", &s.Shown);
    ImGui::BeginDisabled(!s.Shown);
    DrawChoice("Layout", "##layout", &s.Layout, "Panel\0Bar\0Compact\0");
    DrawChoice("Lows", "##lows", &s.Lows, "Off\0" "1% low\0Min and max\0");
    DrawSwitch("Graph", "##graph", &s.Graph);
    DrawChoice("CPU load", "##cpu", &s.CpuLoad, "Off\0Each core\0Overall\0");
    DrawSwitch("GPU load", "##gpu", &s.GpuLoad);
    DrawChoice("Temperature", "##temperature", &s.Temperature, "Off\0Chip\0All\0");
    DrawSwitch("Battery", "##battery", &s.Battery);
    DrawChoice("Corner", "##corner", &s.Corner, "Top left\0Top right\0Bottom left\0Bottom right\0");
    DrawChoice("Size", "##size", &s.TextSize, "Small\0Medium\0Large\0");
    BeginSetting("Background", ControlWidth);
    ImGui::SliderInt("##background", &s.Background, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
    EndSetting();
    ImGui::EndDisabled();
    if (ImGui::Button("Reset", ImVec2(MenuWidth, ControlHeight)))
        s = Settings();
}

static void DrawMenu()
{
    LoadSettings();
    PushTheme();
    // in the middle, but on whole pixels even if a hint makes it higher
    ImGui::SetNextWindowPos(ImVec2(640 - MenuWidth / 2 - ImGui::GetStyle().WindowPadding.x, 40));
    ImGui::SetNextWindowContentSize(ImVec2(MenuWidth, 0));
    if (ImGui::Begin("FPS", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse))
    {
        DrawSettings(g_Settings);
        Overlay_SetHudShown(g_Settings.Shown);
        SaveSettings();
        if (!g_CanSave)
            ImGui::TextColored(ImColor(ErrorColor), "Can't save that, see /logs/nx2-imgui-fps.log");
        if (Overlay_GetStatus().GamePid == 0)
            SmallHint("Shows up when a game is running");
    }
    ImGui::End();
    PopTheme();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-fps";
    info.DrawMenu = DrawMenu;
    info.DrawHud = DrawHud;
    info.HudIntervalMs = IntervalMs;
    g_SamplerError = Sampler_Start(); // the log can't be used yet
    System_Start();
    return Overlay_Run(info);
}
