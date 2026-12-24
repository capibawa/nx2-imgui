#include "draw.h"
#include "imgui.h"
#include "ui.h"

OverlayState g_Overlay;

void Overlay_Draw(const DrawRequest& request)
{
    const OverlayInfo& info = g_Overlay.Info;
    if (request.Opened)
    {
        Ui_Reopen();
        if (request.Menu && info.OpenMenu != nullptr)
            info.OpenMenu();
    }
    Ui_Draw(request.Input, request.Status, [&]
    {
        if (request.Hud)
            info.DrawHud();
        if (request.Menu)
            info.DrawMenu();
    });
}

void Overlay_Stop() { g_Overlay.StopRequested = true; }
void Overlay_SetHudShown(bool shown) { g_Overlay.HudOff = !shown; }
bool Overlay_IsHudShown() { return !g_Overlay.HudOff; }
const OverlayStatus& Overlay_GetStatus() { return g_Overlay.Status; }
