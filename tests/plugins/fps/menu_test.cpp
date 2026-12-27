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
static Sample        g_Sample;
static bool          g_AskedGpu, g_AskedSensors;

u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
static std::string   g_Log;
static bool          g_IsRunning;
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
bool Overlay_SaveSettings(const char* text) { if (g_CanWrite) g_File = text; return g_CanWrite; }
void Overlay_SetHudShown(bool shown) { g_HudShown = shown; }
const OverlayStatus& Overlay_GetStatus() { return g_Status; }
Result Overlay_Run(const OverlayInfo&) { g_IsRunning = true; return 0; }
Result Sampler_Start() { return 0x123; }
void Sampler_Get(u64, Sample* out) { *out = g_Sample; }
void System_Start() {}
SystemStats System_Get(bool gpu, bool sensors)
{
    g_AskedGpu = gpu;
    g_AskedSensors = sensors;
    return { 50, 60, 50, 40, 80 };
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

static float GetRowY(int row) { return GetMenu()->InnerRect.Min.y + 16 + ControlHeight / 2 + row * (ControlHeight + 8); }
static void TapName(int row) { Tap(GetMenu()->Pos.x + 40, GetRowY(row)); }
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
    Check(controls, "and one on its checkbox turns it on again");

    TapName(Row_Show);
    TapName(Row_Graph);
    Check(g_Settings.Graph == 1 && !g_HudShown && Settings_Parse(g_File.c_str()).Shown == 0, "without the hud, the rest is off too, and that is saved");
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

    TapControl(Row_Background);
    Check(g_Settings.Background > 80, "the background can be changed");
    Tap(640, GetRowY(Row_Reset));
    Check(g_Settings == Settings() && Settings_Parse(g_File.c_str()) == Settings(), "reset brings back the defaults");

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
    g_Settings = Settings();

    g_Status.GamePid = 5;
    g_Sample.Stats = { .Fps = 60, .FrameMs = 16.7f, .CoreCount = 3, .CoreLoad = { 10, 50, 90 } };
    Frames(12);
    Check(g_AskedGpu && g_AskedSensors, "the console is asked for what is shown");
    Check(g_Log == "can't read every frame: 0x123\n", "it logs once that the thread doesn't run");
    g_Log.clear();
    g_Sample.Stats.CoreCount = 0;
    g_Sample.Stats.CpuError = 0x456;
    g_Settings.CpuLoad = CpuLoad_Off;
    Frames(12);
    Check(g_Log.empty(), "a cpu load that is off isn't missed");
    g_Settings.CpuLoad = CpuLoad_EachCore;
    Frames(24);
    Check(g_Log == "can't read the load of the cpu: 0x456\n", "otherwise it logs once why there's none");
    g_Settings.GpuLoad = g_Settings.Temperature = 0;
    Frames(12);
    Check(!g_AskedGpu && g_AskedSensors, "the battery needs the sensors too");
    g_Settings.Battery = 0;
    Frames(12);
    Check(!g_AskedGpu && !g_AskedSensors, "and it's not asked for what is off");
    g_Settings = Settings();

    g_CanWrite = false;
    TapName(Row_Graph);
    g_Status.GamePid = 0;
    Frames(20);
    Check(g_HasSaveFailed && GetMenu()->ScrollMax.y == 0 && GetMenu()->Size.y < 720, "it says when it can't save, and that fits");
    g_CanWrite = true;
    TapName(Row_Battery);
    Check(!g_HasSaveFailed && Settings_Parse(g_File.c_str()) == g_Settings, "it tries again at the next change");
    const bool is_on = strcmp(Describe(), "On") == 0;
    g_Settings.Shown = false;
    Check(is_on && strcmp(Describe(), "Off") == 0, "the list of plugins shows if it's on");
    ImGui::DestroyContext();
    return CheckResult();
}
