// the plugins that are connected
#pragma once
#include "link.h"
#include "plugin_picture.h"

struct Plugin
{
    Handle         Session; // INVALID_HANDLE for an empty slot
    LinkConnect    Info;    // no version until it's connected
    TransferMemory Shared;
    bool           Waiting; // for a request
    bool           HudShown;

    // what should be on screen, and if it was asked to draw it
    bool           WantMenu, WantHud;
    bool           Asked, AskedMenu, AskedHud;
    bool           Opened; // since it was asked the last time
    u64            DrawAt;
    bool           HasPicture;
    PluginPicture  Picture;

    bool IsConnected() const { return Session != INVALID_HANDLE && Info.Version != 0; }
    bool IsShown() const { return (WantMenu || WantHud) && HasPicture; }
};

static constexpr int MaxPlugins = 16;

extern Plugin g_Plugins[MaxPlugins];

// control is the session from hen
Result Plugins_Init(Handle control);
void Plugins_Exit();

// handles one message of a plugin, or none until the timeout
void Plugins_Wait(u64 timeout_ns);

void Plugins_Ask(Plugin& plugin, const LinkRequest& request);
// not all of them are done with what they were asked
bool Plugins_AreDrawing();
// since the last call, something that is on screen can look different
bool Plugins_TakeChanges();
// kaihen wants to stop or restart this plugin
bool Plugins_IsExitRequested();
