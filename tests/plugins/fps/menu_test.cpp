// taps through the menu of the fps plugin

#include "../../check.h"
#define main RunPlugin
#include "../../../plugins/fps/main.cpp"
#undef main
#include "ui.h"
#include <stdarg.h>
#include <string>

static u64           g_Ns = 1000000000;
static OverlayStatus g_Status = { .Width = 1920, .Height = 1080 };
static std::string   g_File;
static bool          g_CanWrite = true, g_HudShown;
static int           g_Writes;
static Sample        g_Sample;
static bool          g_AskedGpu, g_AskedSensors;

u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
static std::string   g_Log;
static bool          g_IsRunning;
static OverlayInfo   g_Info;
void Overlay_Log(const char* fmt, ...)
{
    if (!g_IsRunning)
        return; // it doesn't have a file yet
    char line[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    g_Log += line;
    g_Log += '\n';
}
bool Overlay_LoadSettings(char* out, size_t size) { snprintf(out, size, "%s", g_File.c_str()); return true; }
bool Overlay_SaveSettings(const char* text)
{
    g_Writes++;
    if (g_CanWrite)
        g_File = text;
    return g_CanWrite;
}
void Overlay_SetHudShown(bool shown) { g_HudShown = shown; }
const OverlayStatus& Overlay_GetStatus() { return g_Status; }
static int g_Backs;
void Overlay_GoBack() { g_Backs++; }
static GameCounterState g_Counter;
static Result           g_CounterError = 0x789;
static int              g_CounterStarts;
void GameCounter_Start(const CounterFile&) { g_Counter = GameCounterState_Added; g_CounterStarts++; }
Result GameCounter_GetError() { return g_CounterError; }
Result Overlay_Run(const OverlayInfo& info)
{
    g_Info = info;
    Plugin_OnReady();
    Check(g_CounterStarts == 1, "games that start right after the plugin get the counter too");
    g_IsRunning = true;
    info.OnStart();
    Check(g_Log == "can't add the frame counter to games: 0x789\n", "the log says if that didn't work");
    g_Log.clear();
    return 0;
}
Result Sampler_Start() { return 0x123; }
const CounterFile FrameCounterFile = {};
GameCounterState GameCounter_GetState() { return g_Counter; }
void Sampler_Get(u64, Sample* out) { *out = g_Sample; }
void System_Start() {}
static u32    g_AskedCores;
static Result g_CpuError;
SystemStats System_Get(u32 cores, bool gpu, bool sensors)
{
    g_AskedCores = cores;
    g_AskedGpu = gpu;
    g_AskedSensors = sensors;
    SystemStats stats = { .GpuLoad = 50, .ChipTemp = 60, .BoardTemp = 50, .BatteryTemp = 40, .BatteryCharge = 80, .CpuError = g_CpuError };
    if (cores != 0 && g_CpuError == 0)
    {
        stats.CoreCount = 2;
        stats.CoreLoad[1] = 70;
    }
    return stats;
}

static void Frames(int count, const InputState& in = {})
{
    while (count-- > 0)
    {
        g_Ns += 50000000;
        Ui_Draw(in, g_Status, []
        {
            if (g_Status.GamePid != 0)
                DrawHud();
            DrawMenu();
        });
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
            texture->SetStatus(ImTextureStatus_OK);
    }
}

static ImGuiWindow* GetMenu() { return ImGui::FindWindowByName("FPS"); }

static void Tap(float x, float y)
{
    Frames(2, { .Touching = true, .TouchX = x, .TouchY = y });
    Frames(4);
}

// in the order of the menu
enum { Row_Show, Row_Layout, Row_Lows, Row_Graph, Row_CpuLoad, Row_GpuLoad, Row_Temperature, Row_Battery, Row_Corner, Row_Size, Row_Background, Row_Reset };

static float GetRowY(int row) { return GetMenu()->InnerRect.Min.y + 10 + (row + 0.5f) * Theme::Settings::Height; }
static void TapName(int row) { Tap(GetMenu()->Pos.x + 40, GetRowY(row)); }
static void TapReset() { Tap(GetMenu()->Pos.x + GetMenu()->Size.x - 36, GetMenu()->Pos.y + GetMenu()->Size.y - Theme::RowHeight / 2); }
static void TapControl(int row) { Tap(GetMenu()->Pos.x + GetMenu()->Size.x - 36, GetRowY(row)); }

static void Press(u64 button)
{
    Frames(1, { .Buttons = button });
    Frames(3);
}

static bool IsPopupOpen() { return ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup); }

// opens the list and takes the next one
static bool ChooseNext(int row)
{
    TapControl(row);
    const bool opened = IsPopupOpen();
    Press(HidNpadButton_Down); // only shows the highlight again
    Press(HidNpadButton_Down);
    Press(HidNpadButton_A);
    return opened && !IsPopupOpen();
}

static bool HasColor(ImU32 color)
{
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawVert& vtx : list->VtxBuffer)
            if (vtx.col == color)
                return true;
    return false;
}

// everything that was drawn
static std::string GetPicture()
{
    std::string picture;
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        picture.append((const char*)list->VtxBuffer.Data, list->VtxBuffer.Size * sizeof(ImDrawVert));
    return picture;
}

static bool IsSaved() { return g_File == Settings_Format(g_Settings); }

int main()
{
    RunPlugin();
    Ui_Init();
    Frames(5);
    Check(g_HudShown && g_Settings == Settings(), "it starts with the defaults");

    static constexpr struct { int Row; int Settings::*Value; } switches[] =
    {
        { Row_Battery, &Settings::Battery }, { Row_GpuLoad, &Settings::GpuLoad }, { Row_Graph, &Settings::Graph }, { Row_Show, &Settings::Shown },
    };
    bool names = true, controls = true;
    for (const auto& s : switches)
    {
        TapName(s.Row);
        names &= g_Settings.*s.Value == 0;
        TapControl(s.Row);
        controls &= g_Settings.*s.Value == 1;
    }
    Check(names, "a tap on a name turns it off");
    Check(controls, "and one on its switch turns it on again");

    const ImVec2 name(GetMenu()->Pos.x + 40, GetRowY(Row_Graph));
    for (int i = 0; i <= 5; i++)
        Frames(1, { .Touching = true, .TouchX = name.x + i * 10, .TouchY = name.y });
    Frames(4);
    Check(g_Settings.Graph == 1, "a finger that moves doesn't press a row");

    const bool was_on = !HasColor(Theme::Detail::HandleOffColor);
    Frames(2, { .Touching = true, .TouchX = name.x, .TouchY = GetRowY(Row_Show) });
    while (g_Settings.Shown)
        Frames(1);
    Check(was_on && HasColor(Theme::Detail::HandleOffColor), "a switch is off in the same picture as the rows below it");
    Frames(4);
    TapName(Row_Graph);
    Check(g_Settings.Graph == 1 && !g_HudShown && IsSaved(), "without the hud, the rest is off too, and that is saved");
    TapName(Row_Show);

    static constexpr struct { int Row; int Settings::*Value; } choices[] =
    {
        { Row_Layout, &Settings::Layout }, { Row_Lows, &Settings::Lows }, { Row_CpuLoad, &Settings::CpuLoad },
        { Row_Temperature, &Settings::Temperature }, { Row_Corner, &Settings::Corner }, { Row_Size, &Settings::TextSize },
    };
    bool chosen = true;
    for (const auto& c : choices)
    {
        const int old = g_Settings.*c.Value;
        chosen &= ChooseNext(c.Row) && g_Settings.*c.Value == old + 1;
    }
    Check(chosen, "the next one can be chosen in each list");
    TapControl(Row_Layout);
    const bool was_open = IsPopupOpen();
    Press(HidNpadButton_B);
    const bool only_closed = !IsPopupOpen() && g_Backs == 0;
    Press(HidNpadButton_B);
    Check(was_open && only_closed && g_Backs == 1, "b closes the list first, and then leaves the menu");

    Tap(GetMenu()->Pos.x + GetMenu()->Size.x - Theme::WindowPadding - Theme::Settings::NumberWidth - 20, GetRowY(Row_Background));
    Check(g_Settings.Background > 80, "the background can be changed");
    TapReset();
    Check(g_Settings != Settings(), "resetting asks first");
    TapReset();
    Check(g_Settings == Settings() && IsSaved(), "reset brings back the defaults");

    // from reset at the bottom. the first one only shows the highlight again
    Press(HidNpadButton_Up);
    for (int i = 0; i < Row_Reset - Row_Battery; i++)
        Press(HidNpadButton_Up);
    Press(HidNpadButton_A);
    Settings expected;
    expected.Battery = 0;
    Check(g_Settings == expected, "it works with a controller");
    for (int i = 0; i < Row_Background - Row_Battery; i++)
        Press(HidNpadButton_Down);
    Frames(150, { .Buttons = HidNpadButton_A | HidNpadButton_Left });
    Frames(3);
    Check(g_Settings.Background < 30, "holding a and left goes on moving the slider");
    TapName(Row_Graph);
    Check(g_Settings.Graph == 0, "a tap on something else works right after that");

    const float track = GetMenu()->Pos.x + GetMenu()->Size.x - Theme::WindowPadding - Theme::Settings::NumberWidth - Theme::Settings::TrackWidth, y = GetRowY(Row_Background);
    static constexpr struct { float X; int Value; } places[] = { { 12, 0 }, { 112, 50 }, { Theme::Settings::TrackWidth - 12, 100 } };
    bool is_under_finger = true;
    for (const auto& place : places)
    {
        Tap(track + place.X, y);
        is_under_finger &= g_Settings.Background == place.Value;
    }
    Check(is_under_finger, "the handle goes where the finger is");
    TapName(Row_Background);
    TapControl(Row_Background);
    Check(g_Settings.Background == 100, "a tap on its name or number changes nothing");
    const InputState mouse = { .Mouse = MouseSide_Right, .MouseX = track + 112, .MouseY = y };
    Frames(3, { .Mouse = MouseSide_Right, .MouseX = name.x, .MouseY = y });
    const bool was_dark = !HasColor(Theme::HighlightColor);
    Frames(3, mouse);
    Check(was_dark && HasColor(Theme::HighlightColor), "a mouse highlights the row where it can change the slider");
    Frames(3);
    Press(HidNpadButton_Up); // only shows the highlight
    for (int i = 0; i < Row_Reset; i++)
        Press(HidNpadButton_Down);
    Press(HidNpadButton_Up);
    Press(HidNpadButton_A);
    Press(HidNpadButton_Left);
    const int last = g_Settings.Background;
    Frames(1, { .Buttons = HidNpadButton_Left });
    const std::string changed = GetPicture();
    Frames(1);
    Check(last < 100 && g_Settings.Background < last && GetPicture() == changed, "its number moves with it");
    Press(HidNpadButton_A);
    g_Settings = Settings();

    g_Status.GamePid = 5;
    g_Sample.Stats = { .Fps = 60, .FrameMs = 16.7f, .CoreCount = 3, .CoreLoad = { 10, 50, 90 } };
    Frames(12);
    Check(g_AskedGpu && g_AskedSensors, "the console is asked for what is shown");
    Check(g_AskedCores == 0 && g_Data.Game.Stats.CoreCount == 3, "but not for the cpu load if an older kaihen measures it in the game");
    Check(g_Log == "can't read every frame: 0x123\n", "it logs once that the thread doesn't run");
    g_Log.clear();
    g_Sample.Stats.CoreCount = 0;
    g_Sample.Stats.CpuError = 0x123;
    g_Sample.Stats.CoreMask = 0b11;
    Frames(12);
    Check(g_AskedCores == 0b11 && g_Data.Game.Stats.CoreCount == 2 && g_Data.Game.Stats.CoreLoad[1] == 70 && g_Log.empty(), "otherwise the plugin measures the cores of the game");
    g_Sample.Stats.CoreMask = 0;
    Frames(12);
    Check(g_AskedCores == 0x3F, "without access to the game, those that games have");
    g_CpuError = 0x456;
    g_Settings.CpuLoad = CpuLoad_Off;
    Frames(12);
    Check(g_Log.empty() && g_AskedCores == 0, "a cpu load that is off isn't missed");
    g_Settings.CpuLoad = CpuLoad_EachCore;
    Frames(24);
    Check(g_Log == "can't read the load of the cpu: 0x456\n", "otherwise it logs once why there's none");
    g_CpuError = 0;
    g_Settings.GpuLoad = g_Settings.Temperature = 0;
    Frames(12);
    Check(!g_AskedGpu && g_AskedSensors, "the battery needs the sensors too");
    g_Settings.Battery = 0;
    Frames(12);
    Check(!g_AskedGpu && !g_AskedSensors, "and it's not asked for what is off");
    g_Settings = Settings();
    Frames(1);

    g_CanWrite = false;
    const int writes = g_Writes;
    TapName(Row_Graph);
    g_Status.GamePid = 0;
    Frames(20);
    Check(g_Save.Failed && GetMenu()->ScrollMax.y == 0 && GetMenu()->Size.y < 720, "it says when it can't save, and that fits");
    Check(g_Writes == writes + 1, "a failed save doesn't repeat every frame");
    g_CanWrite = true;
    g_Info.OnCloseMenu();
    Check(g_Writes == writes + 2 && IsSaved(), "closing retries an unsaved edit");
    g_Info.OnCloseMenu();
    Check(g_Writes == writes + 2, "closing with no changes doesn't write again");
    TapName(Row_Battery);
    Check(!g_Save.Failed && IsSaved(), "the next change is saved normally");
    g_Settings.Graph ^= 1;
    g_Info.OnCloseMenu();
    Check(IsSaved(), "what isn't saved yet is when the menu closes");
    const auto is_listed = [](const char* text, OverlayDot dot) { return strcmp(g_Info.OnDescribe(), text) == 0 && g_Info.OnGetDot() == dot; };
    const bool is_on = is_listed("On", OverlayDot_Good);
    g_Settings.Shown = false;
    Check(is_on && is_listed("Off", OverlayDot_None), "the list of plugins shows if it's on");
    g_Settings.Shown = true;

    static constexpr struct { GameStatsState State; const char* Text; OverlayDot Dot; Theme::Color Color; GameCounterState Counter = GameCounterState_Added; } states[] =
    {
        { GameStatsState_NoFrames, "Waiting",    OverlayDot_Busy,  Theme::BusyColor },
        { GameStatsState_NoData,   "No counter", OverlayDot_Busy,  Theme::BusyColor },
        { GameStatsState_NoData,   "No counter", OverlayDot_Busy,  Theme::BusyColor, GameCounterState_TooOld },
        { GameStatsState_NoData,   "No counter", OverlayDot_Busy,  Theme::BusyColor, GameCounterState_Failed },
        { GameStatsState_NoAccess, "No access",  OverlayDot_Error, Theme::ErrorColor },
    };
    bool is_shown = true, is_same = true, fits = true;
    for (const auto& state : states)
    {
        g_Status.GamePid = 6;
        g_Sample.Stats = { .State = state.State };
        g_Counter = state.Counter;
        Frames(12);
        is_shown &= is_listed(state.Text, state.Dot) && HasColor(state.Color.Dark);
        is_same &= strncmp(GetStatus().Help, state.Text, strlen(state.Text)) == 0;
        const char* second = strchr(GetStatus().Help, '\n') + 1;
        ImGui::PushFont(nullptr, Theme::SmallTextSize);
        fits &= ImGui::CalcTextSize(GetStatus().Help).x <= MenuWidth - 88 - Theme::Gap && strchr(second, '\n') == nullptr && GetMenu()->ScrollMax.y == 0;
        ImGui::PopFont();
    }
    Check(is_shown && is_same, "the list and the menu say the same about a game without frames");
    Check(fits, "and the menu has space for what to do about it");
    g_Sample.Stats = { .Fps = 60 };
    Frames(12);
    Check(is_listed("On", OverlayDot_Good) && !HasColor(Theme::BusyColor.Dark) && !HasColor(Theme::ErrorColor.Dark), "that goes away with the first frames");
    g_Sample.Stats = { .State = GameStatsState_NoAccess };
    Frames(12);
    g_Status.GamePid = 7;
    Check(is_listed("On", OverlayDot_Good), "nothing is said about the next game before it's read");
    g_Status.GamePid = 0;
    Frames(12);
    Check(is_listed("On", OverlayDot_Good), "or without one");
    g_Settings.Shown = false;
    Frames(2);
    g_File = "background = 300\ncorner = 2\n";
    g_Info.OnStart();
    TapName(Row_Graph);
    g_Info.OnCloseMenu();
    Check(g_Settings.Corner == 2 && g_Log.find("Invalid 'background'") != std::string::npos && g_File == "background = 300\ncorner = 2\n",
        "an invalid setting is logged and the file is preserved");
    Check(g_Save.LoadError.find("background") != std::string::npos && HasColor(Theme::ErrorColor) && GetMenu()->ScrollMax.y == 0,
        "the footer identifies the setting without extra scrolling");
    ImGui::DestroyContext();
    return CheckResult();
}
