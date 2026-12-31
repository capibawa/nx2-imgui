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
static constexpr float FrameRateGap = 8, FrameRateWidths[] = { Width - 3 * 84 - 100 - 4 * FrameRateGap, 84, 84, 84, 100 };

static Settings           g_Settings;
static AutoSave<Settings> g_Save(OwnName);
static bool               g_HasSwitchFailed;

// without the hud, the plugin wouldn't notice that a game with another frame rate started, and the overlay couldn't ask for
// 120 hz, which faster games need too. it can be empty
static void UpdateHudShown(u32 percent) { Overlay_SetHudShown(g_Settings.Shown || !g_Settings.FrameRates.empty() || percent > SpeedNormal); }

static void LoadSettings()
{
    g_Save.Load<0x2000>(g_Settings); // for more than 150 games
    UpdateHudShown(SpeedNormal);
}

static Speed& UpdateSpeed()
{
    Speed& speed = Speed_Update(Overlay_GetStatus().GamePid);
    SpeedCommand wanted = speed.Command;
    wanted.KeepsFrameRate = !g_Settings.ChangeFrames;
    const FrameRate rate = speed.IsOn ? g_Settings.GetFrameRate(speed.ProgramId) : FrameRate_Own;
    if (speed.State == SpeedState_Ready && (speed.Command != wanted || speed.FrameRate != rate))
    {
        speed.Command = wanted;
        speed.FrameRate = rate;
        Speed_Send();
    }
    UpdateHudShown(speed.Command.Percent);
    Plugin_Ask120Hz(Overlay_GetStatus().Handheld && speed.CanChange() && speed.Status.NeedsOverlay120Hz);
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
    if (speed.HasNoFrames)
        return { "Doesn't work", OverlayDot_Error, "It doesn't work with this game." };
    if (speed.Status.FrameCount == 0)
        return { "Waiting", OverlayDot_Busy, "Waiting for the first frame of the game." };
    if (speed.Command.IsPaused)
        return { "Paused", OverlayDot_Busy, "Paused. The music keeps playing." };
    const char* const text = GetChangeText(speed.Command);
    if (speed.Patch == PatchState_Failed && speed.Command.FrameRate != FrameRate_Own)
        return { text, OverlayDot_Error, "This game's patch can't be used. See\n/logs/nx2-imgui-game-tuner.log" };
    if (speed.Patch == PatchState_Blocked)
        return { text, OverlayDot_Busy, "The patch isn't in the game yet, because its\ncode can't be changed. It keeps trying." };
    if (speed.Command.Percent != SpeedNormal && speed.Command.KeepsFrameRate)
        return { text, OverlayDot_Good, "Doesn't get slower or faster? Turn off\n\"Same frame rate at any speed\"." };
    if (speed.Command.Percent > SpeedNormal)
        return { text, OverlayDot_Good, "Some games can't get faster than the screen\nis: 120 fps in handheld, 60 on a TV." };
    return { text, OverlayDot_Good, "The speed stays until you close the game.\nThe frame rate is saved for each game." };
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
    // blue is for what is on, like the chosen frame rate
    if (command.IsPaused ? Theme::MainShortcutButton("Resume###pause", ImGuiKey_GamepadFaceUp, size) : Theme::ShortcutButton("Pause###pause", ImGuiKey_GamepadFaceUp, size))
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

// like "60 and 120 fps"
static std::string GetPatchedRates(const char* last = " and ")
{
    std::string text;
    int count = 0;
    for (u32 rate = FrameRate_120; rate >= FrameRate_30; rate--)
        if (Patches_HasRate((FrameRate)rate))
            text = std::string(FrameRateValues[rate]) + (count++ == 0 ? "" : count == 2 ? last : ", ") + text;
    return text + " fps";
}

struct PatchInfo
{
    std::string Text;
    ImU32       Color;
};

// next to the frame rates. most people don't know that there are patches, so it's always there
static PatchInfo GetPatchInfo(const Speed& speed)
{
    const FrameRate used = (FrameRate)speed.Command.FrameRate;
    switch (speed.Patch)
    {
        case PatchState_None:    return { "No patch", Theme::DimColor };
        case PatchState_Blocked: return { "Patch isn't used yet", Theme::BusyColor };
        case PatchState_Failed:  return { "Patch failed", Theme::ErrorColor };
        case PatchState_Ready:   break;
        default:                 return {};
    }
    if (Patches_HasRate(used))
        return { "Patch in use", Theme::GoodColor };
    return { "Patch for " + GetPatchedRates(), used == FrameRate_Own ? Theme::DimColor : Theme::BusyColor };
}

// why the game can't have the chosen one
static const char* GetLimitHint(const Speed& speed, FrameRate rate)
{
    if (!Needs120Hz(rate))
        return "";
    if (speed.Status.IsWithoutNvn)
        return rate == FrameRate_40 ? "40 fps doesn't work in this game." : "This game can only get 60 fps at most.";
    if (!Overlay_GetStatus().Handheld || speed.Status.IsOnTv)
        return rate == FrameRate_40 ? "40 fps only works in handheld." : "60 fps at most in TV mode.";
    return "";
}

// the plugin can't know if a game needs a patch. it only looks at the game's frames, and a slow game has fewer too
static std::string GetPatchHint(const Speed& speed)
{
    static constexpr char general[] = "Some games need a patch to go above 30 or 60 fps, or to keep their normal speed.";
    const FrameRate used = (FrameRate)speed.Command.FrameRate;
    const std::string& file = Patches_GetFileName();
    switch (speed.Patch)
    {
        case PatchState_Failed:  return std::string("Can't use this game's patch: ") + Patches_GetFailure() + ".";
        case PatchState_Blocked: return "Can't change the game's code yet.";
        case PatchState_Ready:
            if (Patches_HasRate(used))
                return "Uses the patch for this game.";
            return used == FrameRate_Own ? "Choose " + GetPatchedRates(" or ") + " to use this game's patch." : "This game's patch is only for " + GetPatchedRates() + ".";
        default: break;
    }
    if (used == FrameRate_Own)
        return general;
    return "No change, or the wrong speed? Then this game may need a patch" + (file.empty() ? "." : ": " + file);
}

static std::string GetFrameRateHint(const Speed& speed, FrameRate rate)
{
    const bool needs_restart = speed.IsOn && (speed.State == SpeedState_NoModule || speed.State == SpeedState_OldModule);
    if (!speed.CanChange())
        return needs_restart && rate != FrameRate_Own ? "Restart the game to use it." : GetPatchHint({});
    const std::string limit = GetLimitHint(speed, rate);
    if (limit.empty())
        return GetPatchHint(speed);
    // with both, each has one line
    if (speed.Command.FrameRate == FrameRate_Own)
        return limit;
    const std::string& file = Patches_GetFileName();
    return limit + "\n" + (speed.Patch != PatchState_None ? GetPatchHint(speed) : "No change? It may need a patch" + (file.empty() ? "." : ": " + file));
}

static void DrawFrameRate(const Speed& speed)
{
    const FrameRate rate = g_Settings.GetFrameRate(speed.ProgramId);
    Theme::Label("Frame rate", 0);
    const PatchInfo patch = GetPatchInfo(speed);
    ImGui::PushStyleColor(ImGuiCol_Text, patch.Color);
    Theme::TextRight(patch.Text.c_str(), Width);
    ImGui::PopStyleColor();
    for (u32 i = 0; i < IM_COUNTOF(FrameRates); i++)
    {
        if (i > 0)
            ImGui::SameLine(0, FrameRateGap);
        const ImVec2 size(FrameRateWidths[i], 0);
        if (i == rate ? Theme::MainButton(FrameRates[i], size) : Theme::Button(FrameRates[i], size))
            g_Settings.SetFrameRate(speed.ProgramId, (FrameRate)i);
    }
    // always as high as two lines, or the rows would move when a finger is on them
    const float y = ImGui::GetCursorPosY();
    Theme::SmallHint(GetFrameRateHint(speed, rate).c_str(), Width);
    ImGui::SetCursorPosY(y);
    ImGui::Dummy(ImVec2(Width, 2 * Theme::SmallTextSize));
}

static void DrawSpeed(Speed& speed)
{
    ImGui::BeginDisabled(!speed.CanChange());
    {
        Theme::Settings rows(Width);
        int index = (int)(std::find(std::begin(Percents), std::end(Percents), speed.Command.Percent) - std::begin(Percents));
        if (rows.Slider("Speed", &index, 0, IM_COUNTOF(Percents) - 1, [](int i) { return GetPercentText(Percents[std::min<int>(i, IM_COUNTOF(Percents) - 1)]); }))
        {
            speed.Command.Percent = Percents[index];
            Speed_Send();
        }
        // or a turns it off when the menu was just opened
        if (speed.CanChange() && ImGui::IsWindowAppearing())
            ImGui::SetItemDefaultFocus();
    }
    DrawButtons(speed);
    ImGui::EndDisabled();
    Theme::Settings rows(Width);
    bool keeps_frames = !g_Settings.ChangeFrames;
    if (rows.Switch("Same frame rate at any speed", &keeps_frames, "Smoother, but some games won't change speed"))
        g_Settings.ChangeFrames = !keeps_frames;
    rows.Switch("Show the speed during the game", &g_Settings.Shown);
}

static void DrawContents(Speed& speed)
{
    const Settings before = g_Settings;
    const bool has_error = R_FAILED(Modules_GetError()) || Modules_HasGameSpeed();
    {
        Theme::Settings rows(Width);
        ImGui::BeginDisabled(speed.ProgramId == 0 || R_FAILED(Modules_GetError()));
        if (rows.Switch("Use in this game", speed.IsOn, "Don't play online while it's on"))
            g_HasSwitchFailed = !Speed_SetOn(!speed.IsOn);
        ImGui::EndDisabled();
    }
    DrawSpeed(speed);
    ImGui::Separator();
    ImGui::Spacing();
    // it's saved, so it can already be chosen before the restart
    ImGui::BeginDisabled(!speed.IsOn || has_error || speed.Status.HasOtherCounter || speed.HasNoFrames);
    DrawFrameRate(speed);
    ImGui::EndDisabled();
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
