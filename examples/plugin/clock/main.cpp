// a clock that stays on screen in games

#include "imgui.h"
#include "nx2-imgui/overlay.h"
#include <stdio.h>

enum Place { Place_Off, Place_TopLeft, Place_TopRight, Place_BottomLeft, Place_BottomRight, Place_COUNT };

static int  g_Place = Place_TopRight;
static bool g_CanSave; // or it would replace a file that couldn't be read

// not in main, the console can still be starting
static void Start()
{
    static bool was_started;
    if (was_started)
        return;
    was_started = true;
    if (const Result rc = timeInitialize(); R_FAILED(rc))
        Overlay_Log("can't open the clock: 0x%x", rc);
    char text[64];
    int place;
    g_CanSave = Overlay_LoadSettings(text, sizeof(text));
    if (g_CanSave && sscanf(text, "place = %d", &place) == 1 && place >= 0 && place < Place_COUNT)
        g_Place = place;
    Overlay_SetHudShown(g_Place != Place_Off);
}

static bool ReadTime(TimeCalendarTime* out)
{
    u64 now;
    TimeCalendarAdditionalInfo info;
    return R_SUCCEEDED(timeGetCurrentTime(TimeType_UserSystemClock, &now)) && R_SUCCEEDED(timeToCalendarTimeWithMyRule(now, out, &info));
}

static void DrawHud()
{
    Start();
    TimeCalendarTime time;
    if (g_Place == Place_Off || !ReadTime(&time))
        return;
    static constexpr float gap = 16;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const bool is_right = g_Place == Place_TopRight || g_Place == Place_BottomRight, is_bottom = g_Place >= Place_BottomLeft;
    ImGui::SetNextWindowPos(ImVec2(is_right ? screen.x - gap : gap, is_bottom ? screen.y - gap : gap), 0, ImVec2(is_right, is_bottom));
    ImGui::SetNextWindowBgAlpha(0.6f);
    // it's only drawn, and the menu keeps the focus when the clock is turned on
    ImGui::Begin("Clock hud", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing |
                                       ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::Text("%02d:%02d", time.hour, time.minute);
    ImGui::End();
}

static void DrawMenu()
{
    Start();
    ImGui::Begin("Clock", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    if (ImGui::Combo("Show", &g_Place, "Off\0Top left\0Top right\0Bottom left\0Bottom right\0"))
    {
        Overlay_SetHudShown(g_Place != Place_Off);
        char text[64];
        snprintf(text, sizeof(text), "place = %d\n", g_Place);
        if (g_CanSave)
            Overlay_SaveSettings(text);
    }
    ImGui::End();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-clock";
    info.DrawMenu = DrawMenu;
    info.DrawHud = DrawHud;
    info.HudIntervalMs = 1000;
    return Overlay_Run(info);
}
