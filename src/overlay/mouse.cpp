#include "mouse.h"
#include "../common/clock.h"
#include "../common/mouse_control.h"
#include "../plugin/log.h"
#include <stddef.h>
#include <stdlib.h>

static constexpr s32 MaxPointers = 17, MaxSamples = 17, RangeX = 1920, RangeY = 1080;
static constexpr u32 IsOnSurface = 1 << 1;

// what the console writes, as in libounce's nmouse.c. that one only knows the pointer of the game
struct PointerHandle
{
    u64 Id;
    u8  IsUsed;
};

struct PointerSample
{
    u64 Unused1[3];
    s32 X, Y;
    u32 Unused2[5], Flags;
    u8  Unused3[0x40];
};

// the last 80 ms
struct PointerSamples
{
    u64           Unused[2];
    u64           Newest, Count;
    PointerSample Samples[MaxSamples];
};

struct PointerInfo
{
    u32 Types;
    u8  HasTypes;
    u8  Unused[0x17];
};

struct PointerMemory
{
    PointerHandle  Handles[MaxPointers];
    u8             Unused1[0x110];
    PointerSamples Samples[MaxPointers];
    u8             Unused2[0x88];
    PointerInfo    Infos[MaxPointers];
};
static_assert(sizeof(PointerSamples) == 0x818 && offsetof(PointerMemory, Samples) == 0x220 && offsetof(PointerMemory, Infos) == 0x8C40 && sizeof(PointerInfo) == 0x1C);

static PointerMemory* g_Memory; // stays for the next time
static bool g_IsOn;
static MouseControl g_Control;

// InitializeOverlayNmouse of hid:sys. there's also a newer one, 1449
static Result Register(Handle memory)
{
    const struct { s32 RangeX, RangeY; u64 Aruid, Size; } in = { RangeX, RangeY, appletGetAppletResourceUserId(), HID_NMOUSE_TRANSFER_MEMORY_SIZE };
    return serviceDispatchIn(hidsysGetServiceSession(), 1445, in, .in_send_pid = true, .in_num_handles = 1, .in_handles = { memory });
}

static Result Start()
{
    if (g_Memory == nullptr)
        g_Memory = (PointerMemory*)aligned_alloc(0x1000, HID_NMOUSE_TRANSFER_MEMORY_SIZE);
    if (g_Memory == nullptr)
        return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    // fails if the console hasn't given it back since the last time
    TransferMemory memory;
    Result rc = tmemCreateFromMemory(&memory, g_Memory, HID_NMOUSE_TRANSFER_MEMORY_SIZE, Perm_R);
    if (R_FAILED(rc))
        return rc;
    rc = Register(memory.handle);
    tmemCloseHandle(&memory);
    return rc;
}

void Mouse_Start()
{
    if (g_IsOn)
        return;
    const Result rc = Start();
    g_IsOn = R_SUCCEEDED(rc);
    g_Control = {};
    static Result last_error;
    if (R_FAILED(rc) && rc != last_error)
        Overlay_Log("the menu can't use the mouse: 0x%x", rc);
    last_error = rc;
}

void Mouse_Stop()
{
    if (!g_IsOn)
        return;
    // FinalizeOverlayNmouse
    const u64 aruid = appletGetAppletResourceUserId();
    const Result rc = serviceDispatchIn(hidsysGetServiceSession(), 1446, aruid, .in_send_pid = true);
    if (R_FAILED(rc))
        Overlay_Log("can't turn the mouse off: 0x%x", rc);
    // if it's still on, it's used again the next time
    g_IsOn = R_FAILED(rc);
}

static MousePosition ReadPosition(const PointerSamples& samples)
{
    if (__atomic_load_n(&samples.Count, __ATOMIC_ACQUIRE) == 0)
        return {};
    // stays as it is, the console overwrites the oldest one
    const PointerSample& newest = samples.Samples[__atomic_load_n(&samples.Newest, __ATOMIC_ACQUIRE) % MaxSamples];
    return { true, (newest.Flags & IsOnSurface) != 0, newest.X * 1280.0f / RangeX, newest.Y * 720.0f / RangeY };
}

void Mouse_Read(InputState& in)
{
    if (!g_IsOn)
        return;
    MousePosition found[2] = {};
    for (int i = 0; i < MaxPointers; i++)
    {
        const PointerInfo& info = g_Memory->Infos[i];
        if (__atomic_load_n(&g_Memory->Handles[i].IsUsed, __ATOMIC_ACQUIRE) != 1 || (__atomic_load_n(&info.HasTypes, __ATOMIC_ACQUIRE) & 1) == 0)
            continue;
        const u32 types = __atomic_load_n(&info.Types, __ATOMIC_ACQUIRE);
        if (types != HidNmouseType_JoyLeft && types != HidNmouseType_JoyRight)
            continue;
        // other players have some too
        MousePosition& position = found[types == HidNmouseType_JoyRight];
        if (!position.IsKnown)
            position = ReadPosition(g_Memory->Samples[i]);
    }
    g_Control.Update(in, found, NowMs());
}
