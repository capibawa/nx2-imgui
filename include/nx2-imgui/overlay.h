// shows imgui on top of games, for kaihen plugins. nx2-imgui.nso has to be installed too, it
// draws the windows of all plugins. see examples/plugin/demo
//
//   int main() { return Overlay_Run({ .Name = "my-plugin", .OnDrawMenu = DrawMenu }); }
//
// src/mod has the same functions for code inside of a game, see mod.h
#pragma once
#ifndef R_SUCCEEDED // exlaunch has a copy of this in lib.hpp, include that first
#include <switch.h>
#endif

// start with OverlayInfo info = {}. the runtime borrows the strings.
// keep them alive until Overlay_Run returns, or for the lifetime of the mod
struct OverlayInfo
{
    const char* Name;          // of the settings and the log, /logs/<name>.log
    void      (*OnDrawMenu)(); // the game gets no input while it's open. can be null
    void      (*OnDrawHud)();  // stays on screen during the game. can be null
    bool        HudOutsideGames; // over the home menu too, or only in games. not for mods
    u32         HudIntervalMs; // how often the hud is drawn. 0 for 500, and at most 1000 in plugins
    void      (*OnOpenMenu)(); // right before the first OnDrawMenu each time the menu is opened. can be null
    u64         MenuButtons;   // open and close the menu when all of them are down. 0 for both sticks. only for mods
    // right before the plugin stops or restarts, to undo what it changed. kaihen reports a problem after 5 seconds.
    // not after a crash or a forced stop. can be null, not for mods
    void      (*OnStop)();
    const char* Title;         // in the list of plugins, up to 31 bytes. can be null, then it's the name. not for mods
    // up to 31 bytes beside the title, or null. the runtime copies the text just after the callback returns.
    // called while the list is open, once a second or with each hud draw. can be null, not for mods
    const char* (*OnDescribe)();
    // for the details in the menu, like 1.0.0, a name, and github.com/you/my-plugin. up to 15, 31 and 63 bytes. can be null,
    // not for mods, those have a mod.ini
    const char* Version;
    const char* Author;
    const char* Repository;
    // once, before all others except OnStop. for settings, services and what goes on without the menu. if nothing is shown
    // by then, it's called 30 seconds after the plugin started, as the console is still starting before. can be null, not for mods
    void      (*OnStart)();
    // each time after the menu was closed, for example to save what changed. if a plugin stops while it's open, only with
    // an OnStop or after Overlay_Stop. can be null
    void      (*OnCloseMenu)();
};

struct OverlayStatus
{
    bool  Handheld;
    bool  LightTheme;                // the menu theme after applying the user's preference. never in mods
    int   Width, Height;             // of the layer. imgui always has 1280x720
    u64   GamePid;                   // 0 when no game is running, and in mods
    float Redraws;                   // in the last second. nothing is drawn while nothing changes
    float UiMs, DrawMs, PresentMs;   // of all plugins together, average of the last second
};

// call it from main. runs until Overlay_Stop(), and waits if nx2-imgui isn't running.
// in a mod, call it before the game's main. it returns right away. it only changes the game's links to other
// modules, and starts a thread that writes the log if there is a Name
Result Overlay_Run(const OverlayInfo& info);

// from other threads too, but it can take a second
void   Overlay_Stop();
void   Overlay_SetHudShown(bool shown);
bool   Overlay_IsHudShown();
// closes the menu, as its buttons do. does nothing while it isn't open. from other threads too
void   Overlay_CloseMenu();

// borrowed on the drawing thread. copy any fields needed beyond the current callback
const OverlayStatus& Overlay_GetStatus();

// these use the sd card, so in plugins not before one of the On... functions was called. the console is still starting.
// in mods, after Overlay_Run. the settings need a Name, see mod.h for the others
__attribute__((format(printf, 1, 2))) void Overlay_Log(const char* fmt, ...);
// for files of your own, in sdmc:/. mods read them with Mod_ReadFile
bool   Overlay_OpenSdCard();
// there is never half a file at the path, unless the first two times are both cut off. if it was cut off, the path can be missing, and the temporary one has everything.
// that has to be on the sd card too, and only for this path. the next time, it's put back first
bool   Overlay_ReplaceFile(const char* path, const char* temporary, const void* data, size_t size);
// text in /config/<name>/config.ini, empty if missing. size includes the terminator.
// read errors, embedded zeros and short buffers block saving until the next successful load
bool   Overlay_LoadSettings(char* out, size_t size);
bool   Overlay_SaveSettings(const char* text);
