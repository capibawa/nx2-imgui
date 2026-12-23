// shows imgui on top of games, for kaihen plugins. see examples/overlay
//
//   int main() { return Overlay_Run({ .Name = "my-plugin", .MenuCombo = HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Minus, .DrawMenu = DrawMenu }); }
#pragma once
#include <switch.h>

struct OverlayInfo
{
    const char* Name;          // of the log, /kaihen/<name>.log
    u64         MenuCombo;     // buttons that open and close the menu. 0 for no menu
    void      (*DrawMenu)();   // the game gets no input while it's open
    void      (*DrawHud)();    // stays on screen during the game. can be null
    u32         HudIntervalMs; // how often the hud is drawn. 0 for 500
};

struct OverlayStatus
{
    bool  Handheld;
    int   Width, Height;             // of the layer. imgui always has 1280x720
    u64   GamePid;                   // 0 when no game is running
    float Redraws;                   // in the last second. nothing is drawn while nothing changes
    float UiMs, DrawMs, PresentMs;   // average of the last second
};

// call it from main. runs until Overlay_Stop()
Result Overlay_Run(const OverlayInfo& info);
void   Overlay_Stop();

void   Overlay_SetHudShown(bool shown);
bool   Overlay_IsHudShown();

const OverlayStatus& Overlay_GetStatus();

// not before the menu or the hud was drawn, the console is still starting
__attribute__((format(printf, 1, 2))) void Overlay_Log(const char* fmt, ...);
