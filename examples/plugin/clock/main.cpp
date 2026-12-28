// a clock that stays on screen in games

#include "imgui.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <stdio.h>

enum Place { Place_Off, Place_TopLeft, Place_TopRight, Place_BottomLeft, Place_BottomRight, Place_COUNT };

static int  g_Place = Place_TopRight;
static bool g_CanSave; // or it would replace a file that couldn't be read
static bool g_HasSaveFailed;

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
    const bool is_right = g_Place == Place_TopRight || g_Place == Place_BottomRight, is_bottom = g_Place >= Place_BottomLeft;
    Theme::BeginHud("Clock hud", is_right, is_bottom);
    ImGui::Text("%02d:%02d", time.hour, time.minute);
    Theme::EndHud();
}

static void DrawMenu()
{
    Start();
    Theme::BeginWindow("Clock");
    static constexpr float width = 320;
    static constexpr const char* places[] = { "Off", "Top left", "Top right", "Bottom left", "Bottom right" };
    if (Theme::Settings(width).Choice("Corner", &g_Place, places))
    {
        Overlay_SetHudShown(g_Place != Place_Off);
        char text[64];
        snprintf(text, sizeof(text), "place = %d\n", g_Place);
        g_HasSaveFailed = g_CanSave && !Overlay_SaveSettings(text);
    }
    if (!g_CanSave || g_HasSaveFailed)
    {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
        Theme::TextColored(Theme::ErrorColor, "Can't save that, see /logs/nx2-imgui-clock.log");
        ImGui::PopTextWrapPos();
    }
    Theme::EndWindow();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-clock";
    info.Title = "Clock";
    info.OnDrawMenu = DrawMenu;
    info.OnDrawHud = DrawHud;
    info.HudIntervalMs = 1000;
    return Overlay_Run(info);
}
