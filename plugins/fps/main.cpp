// shows the frame rate of the game, and how busy and warm the console is

#include "autosave.h"
#include "bundled.h"
#include "hud.h"

static constexpr u32   IntervalMs = 500;
static constexpr float MenuWidth = 520;

static Settings g_Settings;
static AutoSave<Settings> g_Save;
static HudData  g_Data;
static Result   g_SamplerError;

static void LoadSettings()
{
    char text[1024];
    const bool loaded = Overlay_LoadSettings(text, sizeof(text));
    g_Settings = Settings_Parse(text);
    g_Save.Start(g_Settings, loaded);
    Overlay_SetHudShown(g_Settings.Shown);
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
    if (!g_Settings.Shown)
        return;
    UpdateData();
    Hud_Draw(g_Settings, g_Data);
}

static void DrawSettings(Settings& s)
{
    Theme::Settings rows(MenuWidth);
    rows.Switch("Show HUD", &s.Shown);
    ImGui::BeginDisabled(!s.Shown);
    rows.Choice("Layout", &s.Layout, { "Panel", "Bar", "Compact" });
    rows.Choice("Frame rate stats", &s.Lows, { "Off", "1% low", "Min and max" });
    rows.Switch("Frame time graph", &s.Graph);
    rows.Choice("CPU load", &s.CpuLoad, { "Off", "Each core", "Overall" });
    rows.Switch("GPU load", &s.GpuLoad);
    rows.Choice("Temperature", &s.Temperature, { "Off", "Chip", "All" });
    rows.Switch("Battery", &s.Battery);
    rows.Choice("Corner", &s.Corner, { "Top left", "Top right", "Bottom left", "Bottom right" });
    rows.Choice("Size", &s.TextSize, { "Small", "Medium", "Large" });
    rows.Slider("Background opacity", &s.Background, 0, 100, "%d%%");
    ImGui::EndDisabled();
}

static void DrawFooter()
{
    static constexpr float button_width = 88;
    static constexpr float width = MenuWidth - button_width - Theme::Gap;
    if (!g_Save.CanSave)
        Theme::FooterHint("Can't read settings.\nChanges won't be saved.", width, Theme::ErrorColor);
    else if (g_Save.Failed)
        Theme::FooterHint("Can't save settings. See\n/logs/nx2-imgui-fps.log", width, Theme::ErrorColor);
    else
        Theme::FooterHint(g_Settings.Shown && !Overlay_GetStatus().GamePid ? "Start a game to see the HUD." : "", width);
    if (Theme::Button("Reset", ImVec2(button_width, 0)))
        g_Settings = Settings();
}

static void DrawMenu()
{
    // in the middle, but on whole pixels even if a hint makes it higher
    ImGui::SetNextWindowPos(ImVec2(640 - MenuWidth / 2 - Theme::WindowPadding, 40));
    ImGui::SetNextWindowContentSize(ImVec2(MenuWidth, 0));
    if (Theme::BeginWindow("FPS", nullptr, ImGuiWindowFlags_NoMove))
    {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Theme::Gap / 2);
        const Settings before = g_Settings;
        DrawSettings(g_Settings);
        Theme::Footer(DrawFooter);
        Overlay_SetHudShown(g_Settings.Shown);
        g_Save.Update(g_Settings, before);
    }
    Theme::EndWindow();
}

static const char* Describe() { return g_Settings.Shown ? "On" : "Off"; }

int main()
{
    OverlayInfo info = Bundled::Info("nx2-imgui-fps", "FPS", DrawMenu);
    info.OnDrawHud = DrawHud;
    info.OnDescribe = Describe;
    info.HudIntervalMs = IntervalMs;
    info.OnStart = LoadSettings;
    info.OnCloseMenu = [] { g_Save.Save(g_Settings); };
    g_SamplerError = Sampler_Start(); // the log can't be used yet
    System_Start();
    return Overlay_Run(info);
}
