// fake libounce with only what imgui_impl_ounce.cpp uses. ounce_test.cpp has the keyboard

#pragma once
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int32_t s32;
typedef u32 Result;

#define R_FAILED(rc) ((rc) != 0)
#define R_SUCCEEDED(rc) ((rc) == 0)
#define MAKERESULT(module, description) (((module) & 0x1FF) | ((description) & 0x1FFF) << 9)
enum { Module_Libnx = 345 };
enum { LibnxError_OutOfMemory = 2, LibnxError_LibAppletBadExit = 28 };

struct NWindow {};
struct PadState {};
struct HidAnalogStickState { s32 x, y; };
struct HidTouchState { u32 x, y; };
struct HidTouchScreenState { s32 count; HidTouchState touches[16]; };
enum PadPointerSide { PadPointerSide_None, PadPointerSide_Left, PadPointerSide_Right };
struct PadPointer { bool active; PadPointerSide side; s32 x, y, delta_x, delta_y, wheel_delta_y; u32 buttons_cur, buttons_old; };
struct HidNmouseButtonConfigJoyLeftJcms { u8 selectors[8]; };
struct HidNmouseButtonConfigJoyRightJcms { u8 selectors[8]; };
enum { HidMouseButton_Left = 1, HidMouseButton_Right = 2, HidMouseButton_Middle = 4 };
enum : u64
{
    HidNpadButton_A = 1 << 0, HidNpadButton_B = 1 << 1, HidNpadButton_StickL = 1 << 4, HidNpadButton_StickR = 1 << 5,
    HidNpadButton_L = 1 << 6, HidNpadButton_R = 1 << 7, HidNpadButton_ZL = 1 << 8, HidNpadButton_ZR = 1 << 9,
    HidNpadButton_Down = 1 << 15,
};
static constexpr s32 JOYSTICK_MAX = 0x7FFF;

// set by the tests
inline HidTouchScreenState g_Touch;
inline PadPointer g_Pointer;
inline u64 g_Buttons;
inline u64 g_Tick; // in ns

inline NWindow* nwindowGetDefault() { static NWindow window; return &window; }
inline Result nwindowGetDimensions(NWindow*, u32* width, u32* height) { *width = 1920; *height = 1080; return 0; }
inline u64 armGetSystemTick() { return g_Tick; }
inline u64 armTicksToNs(u64 ticks) { return ticks; }

inline void padUpdate(PadState*) {}
inline bool padIsConnected(const PadState*) { return true; }
inline u64 padGetButtons(const PadState*) { return g_Buttons; }
inline HidAnalogStickState padGetStickPos(const PadState*, u32) { return {}; }
inline Result padPointerInitialize(PadPointer*, s32, s32) { return 0; }
inline void padPointerExit(PadPointer*) {}
inline void padPointerUpdate(PadPointer* pointer, const PadState*)
{
    const u32 buttons_old = pointer->buttons_cur;
    *pointer = g_Pointer;
    pointer->buttons_old = buttons_old;
}
inline Result hidSetNmouseButtonConfigJoyLeftJcms(const HidNmouseButtonConfigJoyLeftJcms*) { return 0; }
inline Result hidSetNmouseButtonConfigJoyRightJcms(const HidNmouseButtonConfigJoyRightJcms*) { return 0; }
inline Result hidSetTouchScreenOutputRanges(s32, s32) { return 0; }
inline void hidInitializeTouchScreen() {}
inline size_t hidGetTouchScreenStates(HidTouchScreenState* states, size_t) { *states = g_Touch; return 1; }

enum PlServiceType { PlServiceType_User };
enum PlSharedFontType
{
    PlSharedFontType_Standard, PlSharedFontType_ChineseSimplified, PlSharedFontType_ExtChineseSimplified,
    PlSharedFontType_ChineseTraditional, PlSharedFontType_KO, PlSharedFontType_NintendoExt,
};
struct PlFontData { void* address; u32 size; };
inline Result plInitialize(PlServiceType) { return 1; }
inline void plExit() {}
inline Result plGetSharedFontByType(PlFontData*, PlSharedFontType) { return 1; }

struct SwkbdConfig
{
    struct { struct { struct { u32 stringLenMax, initialStringOffset, initialStringSize; } arg; } arg; } arg;
    u8* workbuf;
};
Result swkbdCreate(SwkbdConfig* config, s32 max_dictwords);
void swkbdClose(SwkbdConfig* config);
Result swkbdShow(SwkbdConfig* config, char* out, size_t out_size);
inline void swkbdConfigMakePresetDefault(SwkbdConfig* config) { config->arg = {}; }
inline void swkbdConfigMakePresetPassword(SwkbdConfig* config) { config->arg = {}; }
inline void swkbdConfigSetReturnButtonFlag(SwkbdConfig*, bool) {}
inline void swkbdConfigSetStringLenMax(SwkbdConfig* config, u32 max) { config->arg.arg.arg.stringLenMax = max; }

// returns the full length, but writes at most len units
ssize_t utf8_to_utf16(u16* out, const u8* in, size_t len);
