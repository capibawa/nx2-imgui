// how plugins talk to nx2-imgui. a plugin connects through hen and shares some memory. then it asks
// for the next request over and over. the answer comes once a new picture is needed
#pragma once
#include "draw.h"

static constexpr char   LinkPluginName[] = "nx2-imgui"; // its folder in /kaihen/plugins
static constexpr u32    LinkVersion = 2;                // change it with anything here, in picture.h or in DrawRequest
static constexpr size_t LinkMemorySize = 0x200000;
static constexpr Result LinkResult_WrongVersion = MAKERESULT(Module_Libnx, LibnxError_IncompatSysVer);

enum : u32
{
    LinkCommand_Connect,     // LinkConnect and the memory
    LinkCommand_NextRequest, // LinkDone, returns DrawRequest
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

// hen knows all plugins, and ro knows hen
Result Link_OpenHen(Service* out);

// what fits into a message
static_assert(sizeof(LinkConnect) <= 0xC0 && sizeof(LinkDone) <= 0xC0 && sizeof(DrawRequest) <= 0xC0);
