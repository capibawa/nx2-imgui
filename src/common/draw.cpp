#include "draw.h"
#include "imgui.h"
#include "picture.h"
#include "ui.h"
#include <utility>

OverlayState g_Overlay;

void Overlay_CheckClosed(const DrawRequest& request)
{
    // it can be open again already
    if (request.Menu && !request.Opened)
        return;
    if (std::exchange(g_Overlay.IsMenuOpen, false) && g_Overlay.Info.OnCloseMenu != nullptr)
        g_Overlay.Info.OnCloseMenu();
}

void Overlay_Draw(const DrawRequest& request)
{
    g_Overlay.IsMenuOpen = request.Menu;
    const OverlayInfo& info = g_Overlay.Info;
    if (request.Opened)
    {
        // it was for the last time that the menu was open
        g_Overlay.Leave = MenuLeave_None;
        Ui_Reopen();
        if (request.Menu && info.OnOpenMenu != nullptr)
            info.OnOpenMenu();
    }
    Ui_Draw(request.Input, request.Status, [&]
    {
        if (request.Hud)
            info.OnDrawHud();
        if (request.Hud && request.Menu)
            Picture_EndHud();
        if (request.Menu)
            info.OnDrawMenu();
    });
}

void Overlay_Stop() { g_Overlay.StopRequested = true; }
void Overlay_SetHudShown(bool shown) { g_Overlay.HudOff = !shown; }
bool Overlay_IsHudShown() { return !g_Overlay.HudOff; }
void Overlay_CloseMenu() { g_Overlay.Leave = MenuLeave_Close; }
void Overlay_GoBack() { g_Overlay.Leave = MenuLeave_Back; }
const OverlayStatus& Overlay_GetStatus() { return g_Overlay.Status; }
