// the plugins that are connected
#pragma once
#include "../common/clock.h"
#include "../common/link.h"
#include "plugin_picture.h"

enum PluginState
{
    PluginState_New,     // it didn't ask for a request yet
    PluginState_Waiting, // for a request
    PluginState_Drawing, // what it was asked
};

struct PluginContent
{
    bool Menu, Hud;
    bool operator==(const PluginContent&) const = default;
    bool IsEmpty() const { return !Menu && !Hud; }
};

static constexpr int MaxInputs = 8;

struct Plugin
{
    Handle         Session; // INVALID_HANDLE for an empty slot
    LinkConnect    Info;    // no version until it's connected
    TransferMemory Shared;
    PluginState    State;
    bool           HudShown, Asks120Hz;
    bool           Describes; // it was asked for that the last time
    char           Summary[sizeof(LinkDone::Summary)];
    OverlayDot     Dot; // next to it

    PluginContent  Wanted; // what should be on screen
    PluginContent  Asked;  // what it was asked to draw the last time
    bool           Opened; // since it was asked the last time
    InputState     Inputs[MaxInputs]; // for its menu, since it was asked the last time
    int            InputCount;
    u64            DrawAt;
    bool           HasPicture;
    LinkProblem    Problem;    // it can't show what it was asked
    MenuLeave      Leave;      // what it asked for
    PluginPicture  Picture;

    bool IsConnected() const { return Session != INVALID_HANDLE && Info.Version != 0; }
    bool HasMenu() const { return IsConnected() && Info.HasMenu; }
    const char* GetTitle() const { return Info.GetTitle(); }
    bool IsShown() const { return !Wanted.IsEmpty() && HasPicture; }
};

static constexpr int MaxPlugins = 16;

extern Plugin g_Plugins[MaxPlugins];

// was built for a newer overlay, so it can't connect
struct RefusedPlugin
{
    LinkConnect Info; // no version for an empty slot
    u64         TriedAt;

    // it tries again every 3 seconds until it's stopped
    bool IsRunning() const { return Info.Version != 0 && NowMs() - TriedAt < 7000; }
};

extern RefusedPlugin g_RefusedPlugins[MaxPlugins];

// control is the session from hen
Result Plugins_Init(Handle control);
void Plugins_Exit();

// handles one message of a plugin, or none until the timeout
void Plugins_Wait(u64 timeout_ns);

void Plugins_Ask(Plugin& plugin, const DrawRequest& request);
// not all of them are done with what they were asked
bool Plugins_AreDrawing();
// since the last call, something that is on screen can look different
bool Plugins_TakeChanges();
