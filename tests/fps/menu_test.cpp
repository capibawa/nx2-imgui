// taps through the menu of the fps plugin

#include "../check.h"
#define main RunPlugin
#include "../../examples/overlay/fps/main.cpp"
#undef main
#include "ui.h"
#include <string>

static u64           g_Ns = 1000000000;
static OverlayStatus g_Status = { .Width = 1920, .Height = 1080 };
static std::string   g_File;
static bool          g_CanWrite = true, g_HudShown;
static Sample        g_Sample;

u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
void Overlay_Log(const char*, ...) {}
bool Overlay_LoadSettings(char* out, size_t size) { snprintf(out, size, "%s", g_File.c_str()); return true; }
bool Overlay_SaveSettings(const char* text) { if (g_CanWrite) g_File = text; return g_CanWrite; }
void Overlay_SetHudShown(bool shown) { g_HudShown = shown; }
const OverlayStatus& Overlay_GetStatus() { return g_Status; }
Result Overlay_Run(const OverlayInfo&) { return 0; }
Result Sampler_Start() { return 0; }
Sample Sampler_Get(u64) { return g_Sample; }

static void Frames(int count, const InputState& in = {})
{
    while (count-- > 0)
    {
        g_Ns += 50000000;
        Ui_NewFrame(in, g_Status);
        if (g_Status.GamePid != 0)
            DrawHud();
        DrawMenu();
        ImGui::Render();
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

static float GetRowY(int row)
{
    const ImGuiStyle& style = ImGui::GetStyle();
    // the menu's own spacing, a line is between two rows
    return GetMenu()->InnerRect.Min.y + 16 + ControlHeight / 2 + row * (ControlHeight + 2 * 8 + style.SeparatorSize);
}
static void TapName(int row) { Tap(GetMenu()->Pos.x + 40, GetRowY(row)); }
static void TapControl(int row) { Tap(GetMenu()->Pos.x + GetMenu()->Size.x - 36, GetRowY(row)); }

static void Press(u64 button)
{
    Frames(1, { .Buttons = button });
    Frames(3);
}

static float GetHudHeight()
{
    Frames(12);
    return ImGui::FindWindowByName("fps")->Size.y;
}

int main()
{
    Ui_Init();
    Frames(5);
    Check(g_HudShown && g_Settings == Settings(), "it starts with the defaults");

    int Settings::*const switches[] = { &Settings::Shown, &Settings::FrameTime, &Settings::Graph, &Settings::CpuLoad };
    bool names = true, controls = true;
    for (int row = 3; row >= 0; row--)
    {
        TapName(row);
        names &= g_Settings.*switches[row] == 0;
        TapControl(row);
        controls &= g_Settings.*switches[row] == 1;
    }
    Check(names, "a tap on a name turns it off");
    Check(controls, "and one on its checkbox turns it on again");

    TapName(0);
    TapName(1);
    Check(g_Settings.FrameTime == 1 && !g_HudShown && Settings_Parse(g_File.c_str()).Shown == 0, "without the hud, the rest is off too, and that is saved");
    TapName(0);

    TapControl(4);
    const bool opened = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
    Press(HidNpadButton_Down);
    Press(HidNpadButton_A);
    Check(opened && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) && g_Settings.Corner == 1, "another corner can be chosen");

    TapControl(6);
    Check(g_Settings.Background > 80, "the background can be changed");
    Tap(640, GetRowY(7));
    Check(g_Settings == Settings() && Settings_Parse(g_File.c_str()) == Settings(), "reset brings back the defaults");

    static constexpr u64 up = 1 << 13;
    // from reset at the bottom
    for (int i = 0; i < 4; i++)
        Press(up);
    Press(HidNpadButton_A);
    Settings expected;
    expected.CpuLoad = 0;
    Check(g_Settings == expected, "it works with a controller");
    g_Settings = Settings();

    g_Status.GamePid = 5;
    g_Sample.Stats = { .Fps = 60, .FrameMs = 16.7f, .CoreCount = 3, .CoreLoad = { 10, 50, 90 } };
    const float empty = GetHudHeight();
    const float times[] = { 16.7f, 50.0f };
    g_Sample.Times.Add(100000, times, 2);
    const float full = GetHudHeight();
    Check(empty == full && empty > 0, "the hud has the same size before there are frame times");
    g_Settings.FrameTime = 0;
    const float smaller = GetHudHeight();
    g_Settings.Graph = 0;
    Check(smaller < full && GetHudHeight() < smaller, "what is turned off takes no space");
    g_Settings = Settings();

    g_CanWrite = false;
    TapName(1);
    Frames(20);
    Check(!g_CanSave && GetMenu()->ScrollMax.y == 0 && GetMenu()->Size.y < 720, "it says when it can't save, and that fits");
    ImGui::DestroyContext();
    return CheckResult();
}
