// shows the frame rate of the game, and how busy and warm the console is

#include "autosave.h"
#include "bundled.h"
#include "game_counter.h"
#include "hud.h"
#include "nx2-imgui/theme/settings.h"
#include "ready.h"
#include <string.h>

static constexpr char  OwnName[] = "nx2-imgui-fps";
static constexpr u32   IntervalMs = 500;
static constexpr float MenuWidth = 520;
static constexpr u32   GameCores = 0x3F; // the console has the other two for itself

static Settings g_Settings;
static AutoSave<Settings> g_Save(OwnName);
static HudData  g_Data;
static u64      g_DataPid; // the game that it's about
static Result   g_SamplerError;

static void LoadSettings()
{
    g_Save.Load<1024>(g_Settings);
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
    static u64 read_at;
    const u64 pid = Overlay_GetStatus().GamePid;
    const u64 now = NowMs();
    // while the menu is open, the hud is drawn at 60 hz
    if (pid == g_DataPid && now < read_at)
        return;
    g_DataPid = pid;
    read_at = now + IntervalMs * 9 / 10;

    Sampler_Get(pid, &g_Data.Game);
    g_Data.Summary = g_Data.Game.Times.Summarize();

    // some versions of kaihen before 1.0.0 measure the cpu in the game, and don't let plugins do it
    GameStats& game = g_Data.Game.Stats;
    const bool needs_cpu = g_Settings.CpuLoad != CpuLoad_Off && R_FAILED(game.CpuError);
    const u32 cores = game.CoreMask != 0 ? game.CoreMask : GameCores;
    g_Data.System = System_Get(needs_cpu ? cores : 0, g_Settings.GpuLoad, g_Settings.Temperature != Temperature_Off || g_Settings.Battery);
    if (needs_cpu)
    {
        game.CoreCount = g_Data.System.CoreCount;
        memcpy(game.CoreLoad, g_Data.System.CoreLoad, sizeof(game.CoreLoad));
        game.CpuError = g_Data.System.CpuError;
    }

    static Result sampler_error, game_error, cpu_error, gpu_error, temp_error, battery_error;
    LogError("every frame", g_SamplerError, &sampler_error);
    LogError("the game", game.Error, &game_error);
    LogError("the load of the cpu", g_Settings.CpuLoad != CpuLoad_Off ? game.CpuError : 0, &cpu_error);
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

// if nothing in the game counts frames
static const char* GetCounterHelp()
{
    switch (GameCounter_GetState())
    {
    case GameCounterState_Failed:  return "No counter. It can't be added to games, see\n/logs/nx2-imgui-fps.log";
    case GameCounterState_TooOld:  return "No counter. That needs kaiHEN 1.0.0 or later.\nUpdate it, then start the game again.";
    default:                       return "No counter yet. If it stays like this, close\nthe game and open it again.";
    }
}

struct FpsStatus
{
    const char* Text;
    OverlayDot  Dot;
    ImU32       Color; // of the help
    const char* Help;  // starts with the text if something is wrong
};

// the same in the list of plugins and in the menu
static FpsStatus GetStatus()
{
    if (!g_Settings.Shown)
        return { "Off", OverlayDot_None, Theme::DimColor, "" };
    const u64 pid = Overlay_GetStatus().GamePid;
    // the game isn't read for this, it can be behind the home menu
    switch (pid != 0 && pid == g_DataPid ? g_Data.Game.Stats.State : GameStatsState_Ok)
    {
    case GameStatsState_NoFrames: return { "Waiting", OverlayDot_Busy, Theme::BusyColor, "Waiting. No frames in the last second. Some\nhomebrew never says how many it draws." };
    case GameStatsState_NoData:   return { "No counter", OverlayDot_Busy, Theme::BusyColor, GetCounterHelp() };
    case GameStatsState_NoAccess: return { "No access", OverlayDot_Error, Theme::ErrorColor, "No access. Either this is a 32-bit game, or\nkaiHEN's attach module isn't turned on." };
    default:                      return { "On", OverlayDot_Good, Theme::DimColor, pid == 0 ? "Start a game to see the HUD." : "" };
    }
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
    const FpsStatus status = GetStatus();
    if (const std::string error = g_Save.GetError(); !error.empty())
        Theme::FooterHint(error.c_str(), width, Theme::ErrorColor);
    else
        Theme::FooterHint(status.Help, width, status.Color);
    // it's next to the last setting, and there is no way back
    if (Theme::ConfirmButton("Reset", ImVec2(button_width, 0)))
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
    Bundled::EndWindow();
}

// a game only gets the counter if kaihen knows about it before the game starts
void Plugin_OnReady() { GameCounter_Start(FrameCounterFile); }

int main()
{
    OverlayInfo info = Bundled::Info(OwnName, "FPS", DrawMenu);
    info.OnDrawHud = DrawHud;
    info.OnDescribe = [] { return GetStatus().Text; };
    info.OnGetDot = [] { return GetStatus().Dot; };
    info.HudIntervalMs = IntervalMs;
    info.OnStart = []
    {
        LoadSettings();
        GameCounter_Start(FrameCounterFile);
        if (R_FAILED(GameCounter_GetError()))
            Overlay_Log("can't add the frame counter to games: 0x%x", GameCounter_GetError());
    };
    info.OnCloseMenu = [] { g_Save.Save(g_Settings); };
    g_SamplerError = Sampler_Start(); // the log can't be used yet
    System_Start();
    return Overlay_Run(info);
}
