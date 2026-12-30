// what plugins and game mods have in common
#pragma once
#include "input.h"
#include "nx2-imgui/overlay.h"
#include <atomic>

struct DrawRequest
{
    InputState    Input;
    OverlayStatus Status;
    bool          Menu, Hud;  // what to draw. can be nothing, to see if something else changed
    bool          Opened;     // the menu, or the hud after nothing was on screen
    bool          Describe;   // the list of plugins is open
    u32           MissingImage; // there was no memory for it, but now there is. 0 for none. older plugins don't look at it
};

// how a menu asked to be closed
enum MenuLeave : u8
{
    MenuLeave_None,
    MenuLeave_Back, // to the list, if it was opened from there
    MenuLeave_Close,
};

struct OverlayState
{
    OverlayInfo            Info;
    OverlayStatus          Status;
    std::atomic<bool>      StopRequested, HudOff;
    std::atomic<MenuLeave> Leave;
    bool                   IsMenuOpen; // until OnCloseMenu was called
};
extern OverlayState g_Overlay;

inline u32 Overlay_GetHudIntervalMs() { return g_Overlay.Info.HudIntervalMs != 0 ? g_Overlay.Info.HudIntervalMs : 500; }

// before it's drawn, or if nothing is. calls OnCloseMenu if the menu isn't open anymore
void Overlay_CheckClosed(const DrawRequest& request);
// runs imgui. what it drew is in ImGui::GetDrawData()
void Overlay_Draw(const DrawRequest& request);
