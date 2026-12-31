// changes the speed and the frame rate of the game or pauses it, with a module that kaihen adds to it

#include "autosave.h"
#include "bundled.h"
#include "hen.h"
#include "modules.h"
#include "nx2-imgui/theme/settings.h"
#include "ready.h"
#include "refresh_rate.h"
#include "settings.h"
#include "speed.h"
#include <algorithm>

static constexpr char  OwnName[] = "nx2-imgui-game-tuner";
static constexpr float Width = 520;
// the normal one is in the middle of the slider
static constexpr u32 Percents[] = { 10, 25, 50, 75, SpeedNormal, 150, 200, 300, 400 };

// like FrameRate
static constexpr const char* FrameRates[] = { "Game's own", "30 fps", "40 fps", "60 fps", "120 fps" };

static Settings           g_Settings;
static AutoSave<Settings> g_Save(OwnName);
static bool               g_HasSwitchFailed;

// without the hud, the plugin wouldn't notice that a game with another frame rate started, and the overlay couldn't ask for
// 120 hz. it can be empty
static void UpdateHudShown() { Overlay_SetHudShown(g_Settings.Shown || !g_Settings.FrameRates.empty()); }

static void LoadSettings()
{
    g_Save.Load<0x2000>(g_Settings); // for more than 150 games
    UpdateHudShown();
}

static Speed& UpdateSpeed()
{
    Speed& speed = Speed_Update(Overlay_GetStatus().GamePid);
    SpeedCommand wanted = speed.Command;
    wanted.KeepsFrameRate = !g_Settings.ChangeFrames;
    wanted.FrameRate = speed.IsOn ? g_Settings.GetFrameRate(speed.ProgramId) : FrameRate_Own;
    if (speed.State == SpeedState_Ready && speed.Command != wanted)
    {
        speed.Command = wanted;
        Speed_Send();
    }
    // see AsksScreen() in the module
    Plugin_Ask120Hz(Overlay_GetStatus().Handheld && speed.CanChange() && speed.Command.FrameRate >= FrameRate_40 && !speed.Status.CanAskScreen);
    return speed;
}

static const char* GetPercentText(u32 percent)
{
    static char text[16];
    snprintf(text, sizeof(text), "%u%%", percent);
    return text;
}

// what is different from normal
static const char* GetChangeText(const SpeedCommand& command)
{
    static char text[32];
    const char* const rate = FrameRates[command.FrameRate];
    if (command.FrameRate == FrameRate_Own)
        return command.Percent == SpeedNormal ? "On" : GetPercentText(command.Percent);
    if (command.Percent == SpeedNormal)
        return rate;
    snprintf(text, sizeof(text), "%u%%, %s", command.Percent, rate);
    return text;
}

struct SpeedInfo
{
    const char* Text;
    OverlayDot  Dot;
    const char* Help;
};

// the same in the list of plugins and in the menu
static SpeedInfo GetInfo(const Speed& speed)
{
    if (Modules_GetError() == HenResult_UnknownCommand)
        return { "Old kaiHEN", OverlayDot_Error, "This needs kaiHEN 1.0.0 or later. Update\nit, then start the game again." };
    if (R_FAILED(Modules_GetError()))
        return { "Failed", OverlayDot_Error, "It can't be added to games. See\n/logs/nx2-imgui-game-tuner.log" };
    if (Modules_HasGameSpeed())
        return { "Delete Game Speed", OverlayDot_Error, "The old version, Game Speed, is still installed.\nDelete it and restart kaiHEN." };
    if (speed.State == SpeedState_NoGame)
        return { "", OverlayDot_None, "Start a game to change its speed or frame rate." };
    if (speed.State == SpeedState_NoAccess)
        return { "No access", OverlayDot_Error, "No access. Either this is a 32-bit game, or\nkaiHEN's attach module isn't turned on." };
    if (!speed.IsOn)
        return { "Off", OverlayDot_None, "Off in this game. Restart the game after\nyou turn it on." };
    if (speed.State == SpeedState_NoModule)
        return { "Restart the game", OverlayDot_Busy, "Restart the game to load it. If you already\ndid, kaiHEN didn't add it to this game." };
    if (speed.State == SpeedState_OldModule)
        return { "Restart the game", OverlayDot_Busy, "The game still has another version of it.\nRestart the game to update it." };
    if (speed.Status.HasOtherCounter)
        return { "Lite Salt is on", OverlayDot_Error, "It doesn't work together with Lite Salt.\nStop that and restart the game." };
    if (speed.Status.FrameCount == 0)
        return { "Waiting", OverlayDot_Busy, "Waiting for the first frame. If this doesn't\ngo away, it doesn't work with this game." };
    if (speed.Command.IsPaused)
        return { "Paused", OverlayDot_Busy, "Paused. The music keeps playing." };
    const bool has_effect = speed.Command.Percent == SpeedNormal || speed.Status.HasClock;
    return { GetChangeText(speed.Command), OverlayDot_Good, has_effect ? "The speed stays until you close the game.\nThe frame rate is saved for each game." :
        "This game doesn't ask for the time, so it may\nonly get more or fewer frames." };
}

static ImU32 GetHelpColor(OverlayDot dot) { return dot == OverlayDot_Error ? Theme::ErrorColor : dot == OverlayDot_Busy ? Theme::BusyColor : Theme::DimColor; }

static void DrawHud()
{
    const Speed& speed = UpdateSpeed();
    if (!g_Settings.Shown || !speed.CanChange() || (speed.Command.Percent == SpeedNormal && !speed.Command.IsPaused))
        return;
    // the fps plugin has the corners
    Theme::BeginHud("Speed hud", 0.5f, 0);
    if (speed.Command.IsPaused)
        ImGui::TextUnformatted("Paused");
    else
        ImGui::Text("Speed %u%%", speed.Command.Percent);
    Theme::EndHud();
}

static void DrawButtons(Speed& speed)
{
    static constexpr ImVec2 size((Width - 2 * Theme::Gap) / 3, 0);
    SpeedCommand& command = speed.Command;
    const SpeedCommand before = command;
    if (Theme::MainShortcutButton(command.IsPaused ? "Resume###pause" : "Pause###pause", ImGuiKey_GamepadFaceUp, size))
        command.IsPaused = !command.IsPaused;
    ImGui::SameLine();
    ImGui::BeginDisabled(!command.IsPaused);
    if (Theme::ShortcutButton("Next frame", ImGuiKey_GamepadR1, size, ImGuiInputFlags_Repeat))
        command.StepId++;
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (Theme::ShortcutButton("Normal", ImGuiKey_GamepadFaceLeft, size))
    {
        command.Percent = SpeedNormal;
        command.IsPaused = false;
    }
    if (command != before)
        Speed_Send();
}

static void DrawFooter(const Speed& speed)
{
    const SpeedInfo info = GetInfo(speed);
    if (g_HasSwitchFailed)
        Theme::FooterHint("Can't change that. See\n/logs/nx2-imgui-game-tuner.log", Width, Theme::ErrorColor);
    else if (const std::string error = g_Save.GetError(); !error.empty())
        Theme::FooterHint(error.c_str(), Width, Theme::ErrorColor);
    else
        Theme::FooterHint(info.Help, Width, GetHelpColor(info.Dot));
}

static const char* GetFrameRateHint(const Speed& speed, FrameRate rate)
{
    if (speed.Patch == PatchState_Failed)
        return "Can't use this game's patch, see the log";
    if (speed.Patch == PatchState_Blocked)
        return "Can't change the game's code yet";
    if (!Overlay_GetStatus().Handheld && Needs120Hz(rate))
        return rate == FrameRate_40 ? "40 fps only works in handheld" : "60 fps at most on a TV";
    if (speed.Patch == PatchState_Ready && Patches_HasRate(rate))
        return "Uses the patch for this game";
    return rate == FrameRate_Own ? "More frames can also make a game faster" : "Wrong speed? Go back to \"Game's own\"";
}

static void DrawFrameRate(Theme::Settings& rows, const Speed& speed)
{
    int rate = g_Settings.GetFrameRate(speed.ProgramId);
    if (rows.Choice("Frame rate", &rate, IM_COUNTOF(FrameRates), [](int i) { return FrameRates[i]; }, GetFrameRateHint(speed, (FrameRate)rate)))
        g_Settings.SetFrameRate(speed.ProgramId, (FrameRate)rate);
}

static void DrawContents(Speed& speed)
{
    const Settings before = g_Settings;
    {
        Theme::Settings rows(Width);
        ImGui::BeginDisabled(speed.ProgramId == 0 || R_FAILED(Modules_GetError()));
        if (rows.Switch("Use in this game", speed.IsOn, "Don't play online while it's on"))
            g_HasSwitchFailed = !Speed_SetOn(!speed.IsOn);
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!speed.CanChange());
        int index = (int)(std::find(std::begin(Percents), std::end(Percents), speed.Command.Percent) - std::begin(Percents));
        if (rows.Slider("Speed", &index, 0, IM_COUNTOF(Percents) - 1, [](int i) { return GetPercentText(Percents[std::min<int>(i, IM_COUNTOF(Percents) - 1)]); }))
        {
            speed.Command.Percent = Percents[index];
            Speed_Send();
        }
        // or a turns it off when the menu was just opened
        if (speed.CanChange() && ImGui::IsWindowAppearing())
            ImGui::SetItemDefaultFocus();
        ImGui::EndDisabled();
    }
    ImGui::BeginDisabled(!speed.CanChange());
    DrawButtons(speed);
    ImGui::EndDisabled();
    ImGui::Spacing();
    Theme::Settings rows(Width);
    ImGui::BeginDisabled(!speed.CanChange());
    DrawFrameRate(rows, speed);
    ImGui::EndDisabled();
    bool keeps_frames = !g_Settings.ChangeFrames;
    if (rows.Switch("Same frame rate at any speed", &keeps_frames, "Smoother, but some games won't change speed"))
        g_Settings.ChangeFrames = !keeps_frames;
    rows.Switch("Show the speed during the game", &g_Settings.Shown);
    UpdateHudShown();
    g_Save.Update(g_Settings, before);
}

static void DrawMenu()
{
    // at the side, to see what the game does
    ImGui::SetNextWindowPos(ImVec2(16, 16));
    ImGui::SetNextWindowContentSize(ImVec2(Width, 0));
    if (Theme::BeginWindow("Game Tuner", nullptr, ImGuiWindowFlags_NoMove))
    {
        Speed& speed = UpdateSpeed();
        DrawContents(speed);
        Theme::Footer([&] { DrawFooter(speed); });
    }
    Bundled::EndWindow();
}

// a game only gets the module if kaihen knows about it before the game starts
void Plugin_OnReady() { Modules_Start(SpeedModule); }

int main()
{
    OverlayInfo info = Bundled::Info(OwnName, "Game Tuner", DrawMenu);
    info.OnDrawHud = DrawHud;
    info.OnOpenMenu = [] { g_HasSwitchFailed = false; };
    info.OnDescribe = [] { return GetInfo(UpdateSpeed()).Text; };
    info.OnGetDot = [] { return GetInfo(UpdateSpeed()).Dot; };
    info.OnStart = []
    {
        LoadSettings();
        Modules_Start(SpeedModule);
        if (R_FAILED(Modules_GetError()))
            Overlay_Log("can't add the module to games: 0x%x", Modules_GetError());
    };
    info.OnCloseMenu = [] { g_Save.Save(g_Settings); };
    info.OnStop = Speed_Stop;
    return Overlay_Run(info);
}
