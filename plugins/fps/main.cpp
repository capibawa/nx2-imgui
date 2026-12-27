// shows the frame rate of the game, and how busy and warm the console is

#include "clock.h"
#include "hud.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <initializer_list>
#include <stdio.h>

static constexpr u32   IntervalMs = 500, SaveDelayMs = 500;
static constexpr float MenuWidth = 480, ControlWidth = 216; // moves the slider by 2 per percent

static Settings g_Settings, g_Saved;
static bool     g_CanSave, g_HasSaveFailed;
static HudData  g_Data;
static Result   g_SamplerError;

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
    // the sd card can be full now, but not at the next change
    g_HasSaveFailed = !Overlay_SaveSettings(text);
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

    static Result sampler_error, game_error, cpu_error, gpu_error, temp_error, battery_error;
    LogError("every frame", g_SamplerError, &sampler_error);
    LogError("the game", g_Data.Game.Stats.Error, &game_error);
    LogError("the load of the cpu", g_Settings.CpuLoad != CpuLoad_Off ? g_Data.Game.Stats.CpuError : 0, &cpu_error);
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

static void DrawSwitch(const char* name, const char* id, int* value)
{
    if (BeginSetting(name, MenuWidth, ControlHeight))
        *value = !*value;
    bool is_on = *value;
    if (ThemeCheckbox(id, &is_on))
        *value = is_on;
    EndSetting(MenuWidth);
}

static void DrawChoice(const char* name, const char* id, int* value, std::initializer_list<const char*> choices)
{
    BeginSetting(name, MenuWidth, ControlWidth);
    ThemeCombo(id, value, (int)choices.size(), [&](int i) { return choices.begin()[i]; });
    EndSetting(MenuWidth);
}

static void DrawSettings(Settings& s)
{
    DrawSwitch("Show", "##shown", &s.Shown);
    ImGui::BeginDisabled(!s.Shown);
    DrawChoice("Layout", "##layout", &s.Layout, { "Panel", "Bar", "Compact" });
    DrawChoice("Lows", "##lows", &s.Lows, { "Off", "1% low", "Min and max" });
    DrawSwitch("Graph", "##graph", &s.Graph);
    DrawChoice("CPU load", "##cpu", &s.CpuLoad, { "Off", "Each core", "Overall" });
    DrawSwitch("GPU load", "##gpu", &s.GpuLoad);
    DrawChoice("Temperature", "##temperature", &s.Temperature, { "Off", "Chip", "All" });
    DrawSwitch("Battery", "##battery", &s.Battery);
    DrawChoice("Corner", "##corner", &s.Corner, { "Top left", "Top right", "Bottom left", "Bottom right" });
    DrawChoice("Size", "##size", &s.TextSize, { "Small", "Medium", "Large" });
    BeginSetting("Background", MenuWidth, ControlWidth);
    ImGui::SliderInt("##background", &s.Background, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
    EndSetting(MenuWidth);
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
    if (BeginWindow("FPS", ImGuiWindowFlags_NoMove))
    {
        DrawSettings(g_Settings);
        Overlay_SetHudShown(g_Settings.Shown);
        SaveSettings();
        // not both, the window would get higher than the screen
        if (!g_CanSave || g_HasSaveFailed)
            ImGui::TextColored(ImColor(ErrorColor), "Can't save that, see /logs/nx2-imgui-fps.log");
        else if (g_Settings.Shown && Overlay_GetStatus().GamePid == 0)
            SmallHint("Shows up when a game is running.");
    }
    ImGui::End();
    PopTheme();
}

static const char* Describe()
{
    LoadSettings();
    return g_Settings.Shown ? "On" : "Off";
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-fps";
    info.Title = "FPS";
    info.Version = APP_VERSION;
    info.Author = "capibawa";
    info.Repository = "github.com/capibawa/nx2-imgui";
    info.OnDrawMenu = DrawMenu;
    info.OnDrawHud = DrawHud;
    info.OnDescribe = Describe;
    info.HudIntervalMs = IntervalMs;
    g_SamplerError = Sampler_Start(); // the log can't be used yet
    System_Start();
    return Overlay_Run(info);
}
