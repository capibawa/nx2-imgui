// short messages at the top of the screen, over games and the home menu. the same for plugins, mods and apps:
//
//   Overlay_Notify({ .Title = "Download finished", .Text = "duck.png", .Type = OverlayNotification_Good });
//
// nx2-imgui.nso shows them, so it has to be installed, in 0.13.0 or later. nothing else is needed, also no Overlay_Run
#pragma once
#ifndef R_SUCCEEDED // exlaunch has a copy of this in lib.hpp, include that first
#include <switch.h>
#endif

enum OverlayNotificationType : u8
{
    OverlayNotification_Info,    // blue
    OverlayNotification_Good,    // green, something is done
    OverlayNotification_Warning, // yellow
    OverlayNotification_Error,   // red
};

// the strings are copied right away
struct OverlayNotification
{
    const char*             Title;          // up to 63 bytes, longer ones are cut off
    const char*             Text = nullptr; // smaller and below it, up to 111 bytes
    OverlayNotificationType Type = OverlayNotification_Info;
    u32                     DurationMs = 0; // on screen. 0 for 4 seconds, or 8 for an error. at most 30 seconds
};

// from any thread, but in mods only from the game's own ones. it doesn't wait until the message is on screen: that can take a
// moment, for example until the console is unlocked. fails if nx2-imgui isn't running or if too many are waiting, and
// with LibnxError_BadInput if there's no title or nx2-imgui is too old for this
Result Overlay_Notify(const OverlayNotification& notification);
