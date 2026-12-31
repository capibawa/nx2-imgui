#include "mouse.h"
#include "../common/clock.h"
#include "../common/mouse_control.h"
#include "nx2-imgui/links.h"
#include "nx2-imgui/overlay.h"
#include <atomic>
#include <stddef.h>
#include <utility>

static constexpr int PlayerCount = 8, MaxPointers = 17, RangeX = 1920, RangeY = 1080;
static constexpr size_t MemorySize = 0xC000; // that the sdk wants
static constexpr u32 IsRightJoyCon = 1 << 2, IsOnSurface = 1 << 1;

// nn::hid::NmouseState. not libounce's, as other frameworks have older headers
struct PointerState
{
    u64 DeltaTime, SamplingNumber;
    s32 X, Y, RangeX, RangeY;
    s32 WheelY, WheelX;
    u32 Buttons, Flags;
};
static_assert(sizeof(PointerState) == 0x30);

#define STATE_NAME "_ZN2nn3hid14GetNmouseStateEPNS0_11NmouseStateENS0_12NmouseHandleE"

enum { Link_Initialize, Link_InitializeType, Link_Finalize, Link_State, Link_States, Link_RawStates, Link_Count };
static Link g_Links[Link_Count];

// the sdk's own ones, so they aren't blocked
static struct
{
    Result (*Initialize)(void* memory, size_t size, int width, int height, int type);
    Result (*Finalize)();
    int    (*GetHandles)(u64* handles, int count, u32 id);
    bool   (*GetTypes)(u32* out, u64 handle);
    bool   (*GetState)(PointerState* out, u64 handle);
} g_Sdk;

// the sdk stops the game if the mouse is read while it's off. only one can use it, and the game can turn it on or off on any thread
enum class User { None, Game, Mod };
static User g_User;
static std::atomic_flag g_IsLocked;
static std::atomic<bool> g_Blocked;
static bool g_IsReading; // the menu is open
static MouseControl g_Control;
alignas(0x1000) static char g_Memory[MemorySize];

struct UserLock
{
    UserLock() { while (g_IsLocked.test_and_set()) svcSleepThread(100000); }
    ~UserLock() { g_IsLocked.clear(); }
};

// what the game saw last of each one
static struct
{
    std::atomic<u64> Handle;
    std::atomic<s32> X, Y;
} g_Seen[MaxPointers];

template <typename F> static F* GetOriginal(int link, F*) { return (F*)g_Links[link].Original; }

static void StopOwn()
{
    if (g_User == User::Mod)
        if (const Result rc = g_Sdk.Finalize(); R_FAILED(rc))
            Overlay_Log("can't give the mouse back to the game: 0x%x", rc);
    g_User = User::None;
}

static void Initialize(void* memory, size_t size, int width, int height)
{
    UserLock lock;
    StopOwn();
    GetOriginal(Link_Initialize, Initialize)(memory, size, width, height);
    g_User = User::Game;
}

static void InitializeType(void* memory, size_t size, int width, int height, int type)
{
    UserLock lock;
    StopOwn();
    GetOriginal(Link_InitializeType, InitializeType)(memory, size, width, height, type);
    g_User = User::Game;
}

static void Finalize()
{
    UserLock lock;
    GetOriginal(Link_Finalize, Finalize)();
    g_User = User::None;
}

// while the menu is open, nothing moves and no joy-con is on a surface. a game could wait for states if there were none
static void Filter(PointerState* states, int count, u64 handle)
{
    if (count <= 0)
        return;
    auto* seen = g_Seen;
    while (seen < g_Seen + MaxPointers - 1 && seen->Handle != handle && seen->Handle != 0)
        seen++;
    if (!g_Blocked || seen->Handle != handle)
    {
        seen->X = states[0].X;
        seen->Y = states[0].Y;
        seen->Handle = handle;
    }
    if (g_Blocked)
        for (PointerState* state = states; state < states + count; state++)
        {
            state->X = seen->X;
            state->Y = seen->Y;
            state->WheelY = state->WheelX = 0;
            state->Buttons = 0;
            state->Flags &= ~IsOnSurface;
        }
}

static bool GetState(PointerState* state, u64 handle)
{
    const bool result = GetOriginal(Link_State, GetState)(state, handle);
    Filter(state, result, handle);
    return result;
}

static bool GetStates(int* out_count, PointerState* states, int count, u64 handle)
{
    const bool result = GetOriginal(Link_States, GetStates)(out_count, states, count, handle);
    Filter(states, result ? *out_count : 0, handle);
    return result;
}

static int GetRawStates(void* states, int count, const void* handle)
{
    count = GetOriginal(Link_RawStates, GetRawStates)(states, count, handle);
    return g_Blocked ? 0 : count;
}

void Mouse_Init()
{
    g_Links[Link_Initialize] = { "_ZN2nn3hid16InitializeNmouseEPvmii", (void*)Initialize };
    g_Links[Link_InitializeType] = { "_ZN2nn3hid16InitializeNmouseEPvmiiNS0_17NmousePointerTypeE", (void*)InitializeType };
    g_Links[Link_Finalize] = { "_ZN2nn3hid14FinalizeNmouseEv", (void*)Finalize };
    g_Links[Link_State] = { STATE_NAME, (void*)GetState };
    g_Links[Link_States] = { "_ZN2nn3hid15GetNmouseStatesEPiPNS0_11NmouseStateEiNS0_12NmouseHandleE", (void*)GetStates };
    // of the sensor, some games calculate their own pointer with it
    g_Links[Link_RawStates] = { "_ZN2nn3hid13GetJcmsStatesEPNS0_9JcmsStateEiRKNS0_10JcmsHandleE", (void*)GetRawStates };
    Links_Replace(g_Links, Link_Count, false);
}

static bool FindFunctions()
{
    static bool was_searched, is_found;
    if (std::exchange(was_searched, true))
        return is_found;
    // this one returns an error, the game's would stop it
    g_Sdk.Initialize = (decltype(g_Sdk.Initialize))Links_Find("_ZN2nn3hid6detail16InitializeNmouseEPvmiiNS0_17NmousePointerTypeE");
    g_Sdk.Finalize = (decltype(g_Sdk.Finalize))Links_Find("_ZN2nn3hid6detail14FinalizeNmouseEv");
    g_Sdk.GetHandles = (decltype(g_Sdk.GetHandles))Links_Find("_ZN2nn3hid16GetNmouseHandlesEPNS0_12NmouseHandleEij");
    g_Sdk.GetTypes = (decltype(g_Sdk.GetTypes))Links_Find("_ZN2nn3hid16GetNmouseTypeSetEPNS_4util10BitFlagSetILi32ENS0_10NmouseTypeEEENS0_12NmouseHandleE");
    g_Sdk.GetState = (decltype(g_Sdk.GetState))Links_Find(STATE_NAME);
    is_found = g_Sdk.Initialize != nullptr && g_Sdk.Finalize != nullptr && g_Sdk.GetHandles != nullptr && g_Sdk.GetTypes != nullptr && g_Sdk.GetState != nullptr;
    if (!is_found)
        Overlay_Log("the menu can't use the mouse, because the game's sdk doesn't support it");
    return is_found;
}

void Mouse_Start()
{
    static bool has_failed;
    if (has_failed || !FindFunctions())
        return;
    UserLock lock;
    if (g_User == User::None)
    {
        if (const Result rc = g_Sdk.Initialize(g_Memory, MemorySize, RangeX, RangeY, 0); R_FAILED(rc))
        {
            Overlay_Log("the menu can't use the mouse: 0x%x", rc);
            has_failed = true;
            return;
        }
        g_User = User::Mod;
    }
    if (!std::exchange(g_IsReading, true))
        g_Control = {};
}

void Mouse_Read(InputState& in)
{
    if (!g_IsReading)
        return;
    MousePosition found[2] = {};
    {
        UserLock lock;
        for (int i = 0; i <= PlayerCount && g_User != User::None; i++)
        {
            u64 handles[2];
            const int count = g_Sdk.GetHandles(handles, 2, i == PlayerCount ? (u32)HidNpadIdType_Handheld : i);
            for (int j = 0; j < count; j++)
            {
                u32 types;
                PointerState state = {};
                // it can disconnect at any time, and has no range before its first state
                if (!g_Sdk.GetTypes(&types, handles[j]) || !g_Sdk.GetState(&state, handles[j]) || state.RangeX <= 0 || state.RangeY <= 0)
                    continue;
                MousePosition& position = found[(types & IsRightJoyCon) != 0];
                if (!position.IsKnown)
                    position = { true, (state.Flags & IsOnSurface) != 0, state.X * 1280.0f / state.RangeX, state.Y * 720.0f / state.RangeY };
            }
        }
    }
    g_Control.Update(in, found, NowMs());
}

void Mouse_Block(bool block)
{
    g_Blocked = block;
    g_IsReading &= block;
}
