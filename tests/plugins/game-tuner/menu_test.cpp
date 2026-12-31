// taps through the menu of the game tuner plugin

#include "../../check.h"
#define main RunPlugin
#include "../../../plugins/game-tuner/main.cpp"
#undef main
#include "ui.h"
#include <string.h>
#include <string>

static u64           g_Ns = 1000000000;
static OverlayStatus g_Status = { .Handheld = true, .Width = 1920, .Height = 1080 };
static OverlayInfo   g_Info;
static std::string   g_File;
static bool          g_CanWrite = true, g_HudShown, g_CanSetOn = true, g_HasGameSpeed;
static int           g_Backs, g_Sends, g_Stops, g_Starts, g_Logs;
static Result        g_Error;
static Speed         g_Speed;

u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
void Overlay_Log(const char*, ...) { g_Logs++; }
bool Overlay_LoadSettings(char* out, size_t size) { snprintf(out, size, "%s", g_File.c_str()); return true; }
bool Overlay_SaveSettings(const char* text)
{
    if (g_CanWrite)
        g_File = text;
    return g_CanWrite;
}
void Overlay_SetHudShown(bool shown) { g_HudShown = shown; }
static bool g_Asks120Hz;
void Plugin_Ask120Hz(bool ask) { g_Asks120Hz = ask; }
const OverlayStatus& Overlay_GetStatus() { return g_Status; }
void Overlay_GoBack() { g_Backs++; }
Result Overlay_Run(const OverlayInfo& info) { g_Info = info; Plugin_OnReady(); info.OnStart(); return 0; }

const ModuleFile SpeedModule = {};
void Modules_Start(const ModuleFile&) { g_Starts++; }
Result Modules_GetError() { return g_Error; }
bool Modules_HasGameSpeed() { return g_HasGameSpeed; }
// as if each game could have any frame rate
Speed& Speed_Update(u64) { g_Speed.Command.FrameRate = g_Speed.FrameRate; return g_Speed; }
void Speed_Send() { g_Sends++; }
bool Speed_SetOn(bool is_on) { if (g_CanSetOn) g_Speed.IsOn = is_on; return g_CanSetOn; }
void Speed_Stop() { g_Stops++; }
static FrameRate g_PatchedRate;
bool Patches_HasRate(FrameRate rate) { return rate == g_PatchedRate; }

static int  g_HudVertices;
static bool g_IsMenuOpen = true;

static void Frames(int count, const InputState& in = {})
{
    while (count-- > 0)
    {
        g_Ns += 50000000;
        Ui_Draw(in, g_Status, [] { DrawHud(); if (g_IsMenuOpen) DrawMenu(); });
        const ImGuiWindow* hud = ImGui::FindWindowByName("Speed hud");
        g_HudVertices = hud != nullptr && hud->Active ? hud->DrawList->VtxBuffer.Size : 0;
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
            texture->SetStatus(ImTextureStatus_OK);
    }
}

static ImGuiWindow* GetMenu() { return ImGui::FindWindowByName("Game Tuner"); }
static void Tap(float x, float y)
{
    Frames(2, { .Touching = true, .TouchX = x, .TouchY = y });
    Frames(4);
}
static void Press(u64 button)
{
    Frames(1, { .Buttons = button });
    Frames(3);
}

static float GetLeft() { return GetMenu()->Pos.x + Theme::WindowPadding; }
static void TapSwitch() { Tap(GetLeft() + 40, GetMenu()->InnerRect.Min.y + 16 + Theme::RowHeight / 2); }
// where on the track, from 0 to 1
static void TapSpeed(float place)
{
    const float track = GetLeft() + Width - Theme::Settings::NumberWidth - Theme::Settings::TrackWidth;
    Tap(track + 12 + place * (Theme::Settings::TrackWidth - 24), GetMenu()->InnerRect.Min.y + 16 + Theme::RowHeight + Theme::Settings::Height / 2);
}

static void ChooseNextFrameRate()
{
    // above two other rows and the footer
    Tap(GetLeft() + 40, GetMenu()->Pos.y + GetMenu()->Size.y - Theme::RowHeight - 16 - Theme::Settings::Height - Theme::RowHeight * 1.5f);
    Press(HidNpadButton_Down); // only shows the highlight again
    Press(HidNpadButton_Down);
    Press(HidNpadButton_A);
}

static void Load() { g_Speed = { .State = SpeedState_Ready, .ProgramId = 1, .IsOn = true, .Status = { .FrameCount = 1 } }; }

static bool HasColor(ImU32 color)
{
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawVert& vtx : list->VtxBuffer)
            if (vtx.col == color)
                return true;
    return false;
}

int main()
{
    RunPlugin();
    Ui_Init();
    Check(g_Starts == 2 && g_HudShown && g_Info.OnStop == Speed_Stop, "it starts, and ends with the normal speed");
    Frames(5);
    TapSwitch();
    TapSpeed(0);
    Press(HidNpadButton_X);
    Check(!g_Speed.IsOn && g_Sends == 0, "nothing can be changed without a game");

    g_Status.GamePid = 5;
    g_Speed = { .State = SpeedState_NoModule, .ProgramId = 1 };
    Frames(3);
    TapSwitch();
    Check(g_Speed.IsOn && strcmp(g_Info.OnDescribe(), "Restart the game") == 0 && g_Info.OnGetDot() == OverlayDot_Busy, "it can be turned on, and says what to do next");
    TapSpeed(0);
    Press(HidNpadButton_X);
    Check(g_Sends == 0 && !g_Speed.Command.IsPaused, "until then the speed can't change");
    g_CanSetOn = false;
    TapSwitch();
    Check(g_Speed.IsOn && HasColor(Theme::ErrorColor), "it says if turning it off failed");
    g_CanSetOn = true;
    g_Info.OnOpenMenu();

    Load();
    Frames(3);
    Check(g_HudVertices == 0 && strcmp(g_Info.OnDescribe(), "On") == 0, "nothing is shown at the normal speed");
    TapSpeed(0);
    const bool is_slowest = g_Speed.Command.Percent == 10;
    TapSpeed(1);
    const bool is_fastest = g_Speed.Command.Percent == 400;
    TapSpeed(0.5f);
    Check(is_slowest && is_fastest && g_Speed.Command.Percent == SpeedNormal && g_Sends == 3, "the normal speed is in the middle of the slider");
    TapSpeed(0.25f);
    Check(g_Speed.Command.Percent == 50 && g_HudVertices > 0 && strcmp(g_Info.OnDescribe(), "50%") == 0, "another one is shown during the game and in the list");
    Press(HidNpadButton_R);
    Check(g_Speed.Command.StepId == 0, "there's no next frame unless the game is paused");
    Press(HidNpadButton_X);
    Press(HidNpadButton_R);
    Press(HidNpadButton_R);
    Check(g_Speed.Command.IsPaused && g_Speed.Command.StepId == 2 && strcmp(g_Info.OnDescribe(), "Paused") == 0, "x pauses, and r makes one frame");
    Frames(20, { .Buttons = HidNpadButton_R });
    Frames(3);
    Check(g_Speed.Command.StepId > 4, "or more if it's held");
    Press(HidNpadButton_X);
    Check(!g_Speed.Command.IsPaused && g_Speed.Command.Percent == 50, "x goes on at the same speed");
    Press(HidNpadButton_X);
    Press(HidNpadButton_Y);
    Check(!g_Speed.Command.IsPaused && g_Speed.Command.Percent == SpeedNormal && g_HudVertices == 0, "y brings back the normal one");
    const int sends = g_Sends;
    ChooseNextFrameRate();
    const bool is_30 = g_Speed.Command.FrameRate == FrameRate_30;
    ChooseNextFrameRate();
    const bool is_40 = g_Speed.Command.FrameRate == FrameRate_40 && strcmp(g_Info.OnDescribe(), "40 fps") == 0;
    g_Speed.Status.NeedsOverlay120Hz = true;
    Frames(2);
    Check(g_Asks120Hz && strcmp(GetFrameRateHint(g_Speed, FrameRate_40), "40 fps only works in handheld") != 0, "40 fps needs a screen with 120 hz");
    g_Status.Handheld = false;
    Frames(2);
    Check(!g_Asks120Hz && strcmp(GetFrameRateHint(g_Speed, FrameRate_40), "40 fps only works in handheld") == 0, "so the menu says that it's only for handheld");
    g_Status.Handheld = true;
    g_Speed.Status.NeedsOverlay120Hz = false;
    Frames(2);
    ChooseNextFrameRate();
    Check(is_30 && is_40 && g_Speed.Command.FrameRate == FrameRate_60 && g_Sends == sends + 3 && g_Speed.Command.Percent == SpeedNormal, "the frame rate can change without another speed");
    static constexpr char saved[] = "shown = 1\nchange_frames = 1\nframe_rate_0000000000000001 = 60\n";
    Check(g_File == saved && strcmp(g_Info.OnDescribe(), "60 fps") == 0, "it's saved for this game, and the list shows it");
    const float height = GetMenu()->Size.y;
    g_Speed.Patch = PatchState_Failed;
    Frames(2);
    const int failed = GetMenu()->DrawList->VtxBuffer.Size;
    g_Speed.Patch = PatchState_Blocked;
    Frames(2);
    const int blocked = GetMenu()->DrawList->VtxBuffer.Size;
    g_Speed.Patch = PatchState_Ready;
    g_PatchedRate = FrameRate_60;
    Frames(2);
    const int used = GetMenu()->DrawList->VtxBuffer.Size;
    g_PatchedRate = FrameRate_120;
    Frames(2);
    Check(failed != used && blocked != failed && blocked != used && blocked != GetMenu()->DrawList->VtxBuffer.Size && used != GetMenu()->DrawList->VtxBuffer.Size && GetMenu()->Size.y == height, "it says if a patch is used, or can't be");
    g_Speed.Patch = PatchState_None;
    TapSpeed(0.25f);
    Check(strcmp(g_Info.OnDescribe(), "50%, 60 fps") == 0, "next to the speed");
    Press(HidNpadButton_Y);
    Check(g_Speed.Command.FrameRate == FrameRate_60 && g_Speed.Command.Percent == SpeedNormal, "it stays when the speed goes back to normal");
    Load();
    g_Speed.ProgramId = 2;
    Frames(2);
    const bool is_own = g_Speed.Command.FrameRate == FrameRate_Own;
    Load();
    g_Info.OnStart(); // it reads the file again
    Frames(2);
    Check(is_own && g_Speed.Command.FrameRate == FrameRate_60, "the game has it again the next time, but others don't");
    g_CanSetOn = true;
    TapSwitch();
    Frames(2);
    const bool is_off = !g_Speed.IsOn && g_Speed.Command.FrameRate == FrameRate_Own;
    TapSwitch();
    Frames(2);
    Check(is_off && g_Speed.Command.FrameRate == FrameRate_60, "and not while the plugin is off in it");
    g_Settings.SetFrameRate(1, FrameRate_Own);
    Frames(2);
    Check(g_Speed.Command.FrameRate == FrameRate_Own && g_File == "shown = 1\nchange_frames = 1\n", "the game's own isn't in the file");
    g_IsMenuOpen = false;
    Frames(3);
    g_IsMenuOpen = true;
    Ui_Reopen(); // like the plugin does
    Frames(3);
    Press(HidNpadButton_A);
    Press(HidNpadButton_Right);
    Press(HidNpadButton_A);
    Check(g_Speed.IsOn && g_Speed.Command.Percent == 150, "the menu opens with the highlight on the speed");
    g_Speed.Command.Percent = 77;
    Frames(3);
    Check(g_Speed.Command.Percent == 77, "a speed that isn't on the slider stays");
    Load();

    const float bottom = GetMenu()->Pos.y + GetMenu()->Size.y - Theme::RowHeight - 16;
    Tap(GetLeft() + 40, bottom - Theme::Settings::Height / 2);
    Check(!g_HudShown && g_File == "shown = 0\nchange_frames = 1\n", "the hud can be turned off, and that is saved");
    g_Speed.Command.Percent = 50;
    Frames(2);
    Check(g_HudVertices == 0, "then it isn't shown at any speed");
    g_Speed.Command.Percent = 200;
    g_Speed.Status.NeedsOverlay120Hz = true;
    Frames(2);
    Check(g_Asks120Hz && g_HudShown && g_HudVertices == 0, "a faster game needs an empty one, or the overlay couldn't ask for 120 hz");
    g_Speed.Command.Percent = SpeedNormal;
    g_Settings.SetFrameRate(1, FrameRate_60);
    Frames(2);
    Check(g_Asks120Hz && g_HudShown, "and so does one with another frame rate");
    g_Status.Handheld = false;
    Frames(2);
    const bool asks_on_tv = g_Asks120Hz;
    g_Status.Handheld = true;
    g_Speed.Status.NeedsOverlay120Hz = false;
    Frames(2);
    Check(!asks_on_tv && !g_Asks120Hz && g_HudShown, "it doesn't ask on a tv, or if the module doesn't need it");
    g_Settings.SetFrameRate(1, FrameRate_Own);
    Frames(2);
    Check(!g_HudShown, "without another frame rate, the hud is off again");
    Tap(GetLeft() + 40, bottom - Theme::Settings::Height - Theme::RowHeight / 2);
    Check(g_File == "shown = 0\nchange_frames = 0\n" && g_Speed.Command.KeepsFrameRate, "the game gets the other setting too");
    Load();
    Frames(1);
    Check(g_Speed.Command.KeepsFrameRate, "and so does the next one");
    Press(HidNpadButton_B);
    Check(g_Backs == 1, "b leaves the menu");

    const Speed ready = g_Speed;
    static const struct { const char* Text; OverlayDot Dot; Result Error; void (*Change)(); } states[] =
    {
        { "Old kaiHEN",       OverlayDot_Error, HenResult_UnknownCommand, [] {} },
        { "Failed",           OverlayDot_Error, 0x123, [] {} },
        { "Delete Game Speed", OverlayDot_Error, 0, [] { g_HasGameSpeed = true; g_Speed.State = SpeedState_OldModule; } },
        { "",                 OverlayDot_None,  0, [] { g_Speed = {}; } },
        { "No access",        OverlayDot_Error, 0, [] { g_Speed = { .State = SpeedState_NoAccess }; } },
        { "Off",              OverlayDot_None,  0, [] { g_Speed.IsOn = false; } },
        { "Restart the game", OverlayDot_Busy,  0, [] { g_Speed.State = SpeedState_NoModule; } },
        { "Restart the game", OverlayDot_Busy,  0, [] { g_Speed.State = SpeedState_OldModule; } },
        { "Lite Salt is on",  OverlayDot_Error, 0, [] { g_Speed.Status.HasOtherCounter = true; } },
        { "Waiting",          OverlayDot_Busy,  0, [] { g_Speed.Status.FrameCount = 0; } },
        { "Doesn't work",     OverlayDot_Error, 0, [] { g_Speed.Status.FrameCount = 0; g_Speed.HasNoFrames = true; } },
        { "Paused",           OverlayDot_Busy,  0, [] { g_Speed.Command.IsPaused = true; } },
        { "50%",              OverlayDot_Good,  0, [] { g_Speed.Command.Percent = 50; } },
    };
    bool is_same = true, fits = true;
    for (const auto& state : states)
    {
        g_Speed = ready;
        g_Error = state.Error;
        g_HasGameSpeed = false;
        state.Change();
        Frames(3);
        const SpeedInfo info = GetInfo(g_Speed);
        is_same &= strcmp(g_Info.OnDescribe(), state.Text) == 0 && g_Info.OnGetDot() == state.Dot && *info.Help != 0;
        const char* second = strchr(info.Help, '\n');
        ImGui::PushFont(nullptr, Theme::SmallTextSize);
        fits &= ImGui::CalcTextSize(info.Help).x <= Width && (second == nullptr || strchr(second + 1, '\n') == nullptr) && strlen(info.Text) < 32 && GetMenu()->ScrollMax.y == 0;
        ImGui::PopFont();
    }
    Check(is_same, "the list and the menu say what is wrong");
    g_Error = 0;
    g_Speed = ready;
    for (const FrameRate rate : { FrameRate_Own, FrameRate_120 })
    {
        g_Settings.SetFrameRate(1, rate);
        Frames(3);
        fits &= GetMenu()->ScrollMax.y == 0;
    }
    g_Settings.SetFrameRate(1, FrameRate_Own);
    Frames(3);
    Check(fits, "and the menu has space for it");

    Settings settings;
    Check(Settings_Parse("frame_rate_0100000000010000 = 120\nframe_rate_01000000000a0000 = 40\nshown = 0", settings).empty() && settings.GetFrameRate(0x0100000000010000) == FrameRate_120 &&
          settings.GetFrameRate(0x01000000000A0000) == FrameRate_40 && settings.GetFrameRate(5) == FrameRate_Own && settings.Shown == 0, "the frame rates of several games can be read");
    const std::string text = Settings_Format(settings);
    Settings again;
    Check(Settings_Parse(text.c_str(), again).empty() && again == settings, "and written");
    bool refused = true;
    for (const char* wrong : { "frame_rate_0100000000010000 = 45", "frame_rate_0100000000010000 =", "frame_rate_123 = 60", "frame_rate_010000000001000x = 60" })
        refused &= !Settings_Parse(wrong, settings).empty();
    Check(refused, "a mistake in them is found");

    g_File = "shown = 3\n";
    g_Info.OnStart();
    Frames(3);
    g_Info.OnCloseMenu();
    Check(g_File == "shown = 3\n" && HasColor(Theme::ErrorColor), "a file with a mistake stays as it is, and the menu says so");
    ImGui::DestroyContext();
    return CheckResult();
}
