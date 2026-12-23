// how plugins talk to nx2-imgui. a plugin connects through hen and shares some memory. then it asks
// for the next request over and over. the answer comes once a new picture is needed
#pragma once
#include "overlay.h"

static constexpr char   LinkPluginName[] = "nx2-imgui"; // its folder in /kaihen/plugins
static constexpr u32    LinkVersion = 2;                // change it with anything here or in picture.h
static constexpr size_t LinkMemorySize = 0x200000;
static constexpr Result LinkResult_WrongVersion = MAKERESULT(Module_Libnx, LibnxError_IncompatSysVer);

enum : u32
{
    LinkCommand_Connect,     // LinkConnect and the memory
    LinkCommand_NextRequest, // LinkDone, returns LinkRequest
};

struct InputState
{
    u64                 Buttons;
    HidAnalogStickState StickL, StickR;
    bool                Touching;
    float               TouchX, TouchY; // 1280x720
    bool                Home, Power, Capture;
    bool                Chat; // c, once it was down for 225 ms
};

struct LinkConnect
{
    u32  Version;
    u32  HudIntervalMs;
    bool HasMenu, HasHud, HudOutsideGames;
    char Name[32];
};

struct LinkDone
{
    u32  PictureSize; // of the picture in the memory, 0 for nothing
    bool HudShown;
};

struct LinkRequest
{
    InputState    Input;
    OverlayStatus Status;
    bool          Menu, Hud;  // what to draw. can be nothing, to see if something else changed
    bool          Opened;     // the menu, or the hud after nothing was on screen
};

// hen knows all plugins, and ro knows hen
Result Link_OpenHen(Service* out);

// what fits into a message
static_assert(sizeof(LinkConnect) <= 0xC0 && sizeof(LinkDone) <= 0xC0 && sizeof(LinkRequest) <= 0xC0);
