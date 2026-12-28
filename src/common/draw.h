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
};

struct OverlayState
{
    OverlayInfo       Info;
    OverlayStatus     Status;
    std::atomic<bool> StopRequested, HudOff, CloseRequested;
};
extern OverlayState g_Overlay;

inline u32 Overlay_GetHudIntervalMs() { return g_Overlay.Info.HudIntervalMs != 0 ? g_Overlay.Info.HudIntervalMs : 500; }

// runs imgui. what it drew is in ImGui::GetDrawData()
void Overlay_Draw(const DrawRequest& request);
