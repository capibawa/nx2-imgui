// how plugins talk to nx2-imgui. a plugin connects through hen and shares some memory. then it asks
// for the next request over and over. the answer comes once a new picture is needed. if that doesn't fit, it shares
// larger memory first
#pragma once
#include "draw.h"
#include <stddef.h>

static constexpr char   LinkPluginName[] = "nx2-imgui"; // its folder in /kaihen/plugins
// change it with anything here, in picture.h or in DrawRequest. older plugins don't have the last fields of LinkConnect and
// LinkDone. those need at least 32 bytes, as the size of a message can be a few bytes too large
static constexpr u32    LinkVersion = 5;
static constexpr u32    LinkVersion_NoImages = 4;       // plugins built for 0.10.0 to 0.11.1. their pictures just don't have any
static constexpr u32    LinkVersion_NoMouse = 3;        // plugins built for 0.9.0 and 0.9.1. gets LinkOldRequest
static constexpr u32    LinkVersion_FixedMemory = 2;    // plugins built for 0.6.0 to 0.8.0. gets LinkOldRequest, and always shares LinkMaxMemorySize
static constexpr size_t LinkFirstMemorySize = 0x20000, LinkMaxMemorySize = 0x200000; // doubled until a picture fits
static constexpr Result LinkResult_WrongVersion = MAKERESULT(Module_Libnx, LibnxError_IncompatSysVer);

enum : u32
{
    LinkCommand_Connect,     // LinkConnect and the memory
    LinkCommand_NextRequest, // LinkDone, returns DrawRequest
    LinkCommand_SetMemory,   // LinkMemory and the memory, instead of the last one
    // the overlay of 0.10.0 doesn't know these and disconnects the plugin, which closes the menu too
    LinkCommand_CloseMenu,
    LinkCommand_GoBack,      // closes it too, unless it was opened from the list
};

// an overlay that is too old for a plugin still reads who it is, so add new fields only at the end
struct LinkConnect
{
    u32  Version;
    u32  HudIntervalMs;
    bool HasMenu, HasHud, HudOutsideGames;
    char Name[32];
    char Title[32]; // can be empty, and older plugins don't have it
    // can be empty, and plugins built for 0.10.0 or before don't have them
    char PluginVersion[16];
    char Author[32];
    char Repository[64];

    const char* GetTitle() const { return Title[0] != 0 ? Title : Name; }
};

// why a plugin can't show its windows
enum LinkProblem : u8
{
    LinkProblem_None,
    LinkProblem_NoMemory,
    LinkProblem_TooLarge, // the picture
};

struct LinkDone
{
    u32         PictureSize; // of the picture in the memory, 0 for nothing
    bool        HudShown;
    LinkProblem Problem; // not in LinkVersion_FixedMemory
    char        Summary[32]; // can be empty, and older plugins don't have it
    OverlayDot  Dot;          // next to the summary. plugins built for 0.10.0 or before don't have it
    bool        HasMoreImages; // the next picture has more of them, so don't wait with it for the next hud
    bool        Asks120Hz;    // while its hud is wanted. it was reserved before, so older ones ignore it or don't ask
    u8          Reserved[29]; // or the overlay couldn't tell if there is a dot
};

// DrawRequest up to LinkVersion_NoMouse
struct LinkOldRequest
{
    alignas(InputState) u8 Input[offsetof(InputState, Mouse)];
    OverlayStatus Status;
    bool          Menu, Hud, Opened;
};

struct LinkMemory
{
    u32 Size; // the console can only map all of it
};

// hen knows all plugins, and ro knows hen
Result Link_OpenHen(Service* out);

// it was padding before, so older plugins get as much as they expect
static_assert(sizeof(DrawRequest) == offsetof(DrawRequest, MissingImage) + sizeof(u32) && offsetof(DrawRequest, MissingImage) % 8 == 4);

// what fits into a message
static_assert(sizeof(LinkConnect) <= 0xC0 && sizeof(LinkDone) <= 0xC0 && sizeof(DrawRequest) <= 0xC0);
