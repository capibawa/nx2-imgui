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
#include <utility>

static constexpr char  OwnName[] = "nx2-imgui-game-tuner";
static constexpr float Width = 520; // any wider, and the menu would cover the speed at the top
static constexpr float CardPadding = 16, CardWidth = Width - 2 * CardPadding; // the width is of what's in a card
// the normal one is in the middle of the slider
static constexpr u32 Percents[] = { 10, 25, 50, 75, SpeedNormal, 150, 200, 300, 400 };

// like FrameRate
static constexpr const char* FrameRates[] = { "Game", "30", "40", "60", "120" };
static constexpr float FrameRateInset = 4, FrameRateWidth = (CardWidth - 2 * FrameRateInset) / IM_COUNTOF(FrameRates); // of the buttons in their field

static Settings           g_Settings;
static AutoSave<Settings> g_Save(OwnName);
static bool               g_HasSwitchFailed, g_IsInOptions;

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
        snprintf(text, sizeof(text), "%s fps", rate);
    else
        snprintf(text, sizeof(text), "%u%%, %s fps", command.Percent, rate);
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
        return { "Off", OverlayDot_None, "Off in this game. After turning it on,\nrestart the game." };
    if (speed.State == SpeedState_NoModule)
        return { "Restart the game", OverlayDot_Busy, "Restart the game to load it. If you already\ndid, kaiHEN didn't add it to this game." };
    if (speed.State == SpeedState_OldModule)
        return { "Restart the game", OverlayDot_Busy, "The game still has another version of it.\nRestart the game to update it." };
    if (speed.Status.HasOtherCounter)
        return { "Lite Salt is on", OverlayDot_Error, "It doesn't work together with Lite Salt.\nStop Lite Salt and restart the game." };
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
        return { text, OverlayDot_Good, "Doesn't get slower or faster? In the options,\nturn off \"Same frame rate at any speed\"." };
    if (speed.Command.Percent > SpeedNormal)
        return { text, OverlayDot_Good, "Some games can't run faster than the screen:\n120 fps in handheld, 60 fps on a TV." };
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

// a panel that is as high as what draw() adds
template<typename F> static void DrawCard(F&& draw)
{
    static constexpr float radius = 14;
    ImGui::Dummy(ImVec2(0, 4)); // more space than between controls
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 start = ImGui::GetCursorPos(), min = ImGui::GetCursorScreenPos();
    list->ChannelsSplit(2);
    list->ChannelsSetCurrent(1);
    ImGui::SetCursorPos(ImVec2(start.x + CardPadding, start.y + CardPadding));
    ImGui::BeginGroup();
    draw();
    ImGui::EndGroup();
    const ImVec2 size(Width, ImGui::GetItemRectSize().y + 2 * CardPadding);
    list->ChannelsSetCurrent(0);
    list->AddRectFilled(min, ImVec2(min.x + size.x, min.y + size.y), Theme::Detail::PanelColor, radius);
    list->ChannelsMerge();
    ImGui::SetCursorPos(start);
    ImGui::Dummy(size);
}

// the value is on the right
static void DrawHeading(const char* name, const char* value, float value_size, ImU32 color, bool has_dot = false)
{
    static constexpr float height = 34, name_size = 20;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::PushFont(nullptr, name_size);
    Theme::DrawText(ImVec2(pos.x, pos.y + (height - name_size) / 2), CardWidth, name);
    ImGui::PopFont();
    ImGui::PushFont(nullptr, value_size);
    const float width = ImGui::CalcTextSize(value).x, x = pos.x + CardWidth - width;
    Theme::DrawText(ImVec2(x, pos.y + (height - value_size) / 2), width, value, color);
    ImGui::PopFont();
    if (has_dot)
        Theme::DrawStatusDot(ImVec2(x - 12, pos.y + height / 2 + Theme::Detail::LetterOffset), color);
    ImGui::Dummy(ImVec2(CardWidth, height));
}

static void DrawButtons(Speed& speed)
{
    static constexpr ImVec2 size((CardWidth - 2 * Theme::Gap) / 3, 44);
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
        return rate == FrameRate_40 ? "40 fps doesn't work in this game." : "This game can't go above 60 fps.";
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
        return needs_restart ? "Restart the game to change it." : GetPatchHint({});
    const std::string limit = GetLimitHint(speed, rate);
    if (limit.empty())
        return GetPatchHint(speed);
    // with both, each has one line
    if (speed.Command.FrameRate == FrameRate_Own)
        return limit;
    const std::string& file = Patches_GetFileName();
    return limit + "\n" + (speed.Patch != PatchState_None ? GetPatchHint(speed) : "No change? It may need a patch" + (file.empty() ? "." : ": " + file));
}

// in one field, because only one of them can be on
static void DrawFrameRates(u64 program_id, FrameRate chosen)
{
    static constexpr ImVec2 size(CardWidth, Theme::ControlHeight + 2 * FrameRateInset);
    const ImVec2 start = ImGui::GetCursorPos(), min = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(min, ImVec2(min.x + size.x, min.y + size.y), ImGui::GetColorU32(Theme::Detail::FieldColor), Theme::ControlRadius + FrameRateInset);
    ImGui::SetCursorPos(ImVec2(start.x + FrameRateInset, start.y + FrameRateInset));
    ImGui::PushStyleColor(ImGuiCol_Button, 0);
    for (u32 i = 0; i < IM_COUNTOF(FrameRates); i++)
    {
        if (i > 0)
            ImGui::SameLine(0, 0);
        static constexpr ImVec2 button(FrameRateWidth, 0);
        if (i == chosen ? Theme::MainButton(FrameRates[i], button) : Theme::Button(FrameRates[i], button))
            g_Settings.SetFrameRate(program_id, (FrameRate)i);
    }
    ImGui::PopStyleColor();
    ImGui::SetCursorPos(start);
    ImGui::Dummy(size);
}

static void DrawFrameRate(const Speed& speed)
{
    const FrameRate rate = g_Settings.GetFrameRate(speed.ProgramId);
    const PatchInfo patch = GetPatchInfo(speed);
    DrawHeading("Frame rate", patch.Text.c_str(), Theme::SmallTextSize, patch.Color, !patch.Text.empty() && patch.Color != Theme::DimColor);
    DrawFrameRates(speed.ProgramId, rate);
    // always as high as two lines, or the rows would move when a finger is on them
    const float y = ImGui::GetCursorPosY();
    Theme::SmallHint(GetFrameRateHint(speed, rate).c_str(), CardWidth);
    ImGui::SetCursorPosY(y);
    ImGui::Dummy(ImVec2(CardWidth, 2 * Theme::SmallTextSize));
}

static void DrawSpeed(Speed& speed)
{
    const SpeedCommand& command = speed.Command;
    const ImU32 color = command.IsPaused ? Theme::BusyColor : command.Percent != SpeedNormal ? Theme::AccentColor : Theme::TextColor;
    DrawHeading("Speed", command.IsPaused ? "Paused" : GetPercentText(command.Percent), 28, color);
    static constexpr int count = IM_COUNTOF(Percents);
    int index = (int)(std::find(std::begin(Percents), std::end(Percents), command.Percent) - std::begin(Percents));
    ImGui::SetNextItemWidth(CardWidth);
    if (Theme::Slider("##speed", &index, 0, count - 1, ""))
    {
        speed.Command.Percent = Percents[index];
        Speed_Send();
    }
    // or a turns it off when the menu was just opened
    if (speed.CanChange() && ImGui::IsWindowAppearing())
        ImGui::SetItemDefaultFocus();
    // below the places where the handle stops
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::PushFont(nullptr, Theme::SmallTextSize);
    for (int i = 0; i < count; i += 2)
    {
        const char* const text = GetPercentText(Percents[i]);
        const float width = ImGui::CalcTextSize(text).x;
        Theme::DrawText(ImVec2(pos.x + CardWidth * (i + 0.5f) / count - width / 2, pos.y), width, text, Theme::DimColor);
    }
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(CardWidth, 20));
    DrawButtons(speed);
}

static void DrawMain(Speed& speed, bool was_in_options)
{
    {
        Theme::Settings rows(Width);
        ImGui::BeginDisabled(speed.ProgramId == 0 || R_FAILED(Modules_GetError()));
        if (rows.Switch("Use in this game", speed.IsOn, "Don't play online while it's on"))
            g_HasSwitchFailed = !Speed_SetOn(!speed.IsOn);
        ImGui::EndDisabled();
    }
    // the frame rate is saved, but a choice that does nothing until the restart looks broken
    ImGui::BeginDisabled(!speed.CanChange());
    DrawCard([&] { DrawSpeed(speed); });
    DrawCard([&] { DrawFrameRate(speed); });
    ImGui::EndDisabled();
    ImGui::Dummy(ImVec2(0, 0));
    if (Theme::Settings(Width).Link("Options"))
        g_IsInOptions = true;
    if (was_in_options)
        ImGui::FocusItem();
    Theme::Footer([&] { DrawFooter(speed); });
}

static void DrawOptions()
{
    const bool goes_back = Theme::Page({ "Options" }, Width, []
    {
        {
            Theme::Settings rows(Width);
            bool keeps_frames = !g_Settings.ChangeFrames;
            if (rows.Switch("Same frame rate at any speed", &keeps_frames, "Smoother, but some games won't change speed"))
                g_Settings.ChangeFrames = !keeps_frames;
            rows.Switch("Show the speed during the game", &g_Settings.Shown);
        }
        if (const std::string error = g_Save.GetError(); !error.empty())
            Theme::Footer([&] { Theme::FooterHint(error.c_str(), Width, Theme::ErrorColor); });
    });
    if (goes_back)
        g_IsInOptions = false;
}

static void DrawMenu()
{
    const bool is_in_options = g_IsInOptions;
    // at the side, to see what the game does
    ImGui::SetNextWindowPos(ImVec2(16, 16));
    ImGui::SetNextWindowContentSize(ImVec2(Width, 0));
    if (Theme::BeginWindow("Game Tuner", nullptr, ImGuiWindowFlags_NoMove))
    {
        Speed& speed = UpdateSpeed();
        const Settings before = g_Settings;
        static bool was_in_options;
        const bool is_new_page = std::exchange(was_in_options, is_in_options) != is_in_options;
        // or it would stay at a button that is gone
        if (is_new_page)
            Bundled::FocusFirstItem();
        if (is_in_options)
            DrawOptions();
        else
            DrawMain(speed, is_new_page && !ImGui::IsWindowAppearing());
        g_Save.Update(g_Settings, before);
    }
    Bundled::EndWindow(!is_in_options);
}

// a game only gets the module if kaihen knows about it before the game starts
void Plugin_OnReady() { Modules_Start(SpeedModule); }

int main()
{
    OverlayInfo info = Bundled::Info(OwnName, "Game Tuner", DrawMenu);
    info.OnDrawHud = DrawHud;
    info.OnOpenMenu = [] { g_HasSwitchFailed = g_IsInOptions = false; };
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
