#include "draw.h"
#include "imgui.h"
#include "ui.h"

OverlayState g_Overlay;

void Overlay_Draw(const DrawRequest& request)
{
    const OverlayInfo& info = g_Overlay.Info;
    if (request.Opened)
    {
        // it was for the last time that the menu was open
        g_Overlay.CloseRequested = false;
        Ui_Reopen();
        if (request.Menu && info.OnOpenMenu != nullptr)
            info.OnOpenMenu();
    }
    Ui_Draw(request.Input, request.Status, [&]
    {
        if (request.Hud)
            info.OnDrawHud();
        if (request.Menu)
            info.OnDrawMenu();
    });
}

void Overlay_Stop() { g_Overlay.StopRequested = true; }
void Overlay_SetHudShown(bool shown) { g_Overlay.HudOff = !shown; }
bool Overlay_IsHudShown() { return !g_Overlay.HudOff; }
void Overlay_CloseMenu() { g_Overlay.CloseRequested = true; }
const OverlayStatus& Overlay_GetStatus() { return g_Overlay.Status; }
