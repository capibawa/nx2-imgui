#include "mouse.h"
#include "../../check.h"
#include <string.h>
#include <string>

static struct
{
    u64    Ns = 1000000000;
    u8*    Memory;     // null while the mouse is off
    bool   IsReturned = true;
    int    OpenHandles;
    Result Error;
    std::string Log;
} g_Console;

u64 armGetSystemTick() { return g_Console.Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
void Overlay_Log(const char* fmt, ...) { g_Console.Log += fmt; }
Service* hidsysGetServiceSession() { return nullptr; }
u64 appletGetAppletResourceUserId() { return 5; }

static void* g_Shared;
Result tmemCreateFromMemory(TransferMemory* t, void* memory, size_t size, u32 perm)
{
    if (!g_Console.IsReturned)
        return 1;
    Check((u64)memory % 0x1000 == 0 && size == 0xC000 && perm == Perm_R, "the console can only read its memory");
    *t = { 9, size, perm };
    g_Shared = memory;
    g_Console.OpenHandles++;
    return 0;
}
Result tmemCloseHandle(TransferMemory*) { g_Console.OpenHandles--; return 0; }

Result serviceDispatchImpl(Service*, u32 id, const void* in, size_t in_size, void*, size_t, ServiceDispatchParams params)
{
    if (id == 1445)
    {
        const u32 expected[] = { 1920, 1080, 5, 0, 0xC000, 0 };
        Check(in_size == sizeof(expected) && memcmp(in, expected, sizeof(expected)) == 0 && params.in_send_pid && params.in_num_handles == 1 && params.in_handles[0] == 9, "it asks for the mouse of overlays");
        if (g_Console.Error != 0)
            return g_Console.Error;
        g_Console.Memory = (u8*)g_Shared;
        memset(g_Console.Memory, 0, 0xC000);
        return 0;
    }
    Check(id == 1446 && in_size == 8 && params.in_send_pid, "and gives it back");
    g_Console.Memory = nullptr;
    return 0;
}

template <typename T> static void Write(size_t offset, T value) { memcpy(g_Console.Memory + offset, &value, sizeof(value)); }

static void SetPosition(int index, u32 types, s32 x, s32 y, u32 flags = 3)
{
    static u64 newest;
    newest = (newest + 1) % 17;
    Write<u8>(index * 0x10 + 8, 1);
    Write<u32>(0x8C40 + index * 0x1C, types);
    Write<u8>(0x8C40 + index * 0x1C + 4, 1);
    const size_t samples = 0x220 + index * 0x818;
    Write<s32>(samples + 0x20 + newest * 0x78 + 8 + 0x10, x);
    Write<s32>(samples + 0x20 + newest * 0x78 + 8 + 0x14, y);
    Write<u32>(samples + 0x20 + newest * 0x78 + 8 + 0x2C, flags);
    Write<u64>(samples + 0x10, newest);
    Write<u64>(samples + 0x18, 16);
}

static InputState Read(InputState in = {})
{
    g_Console.Ns += 16000000;
    Mouse_Read(in);
    return in;
}

int main()
{
    Check(Read().Mouse == MouseSide_None, "there's no mouse without the menu");
    g_Console.Error = 0x123;
    Mouse_Start();
    Mouse_Start();
    Check(!g_Console.Log.empty() && g_Console.Log.find("can't use the mouse") == g_Console.Log.rfind("can't use the mouse") && Read().Mouse == MouseSide_None, "an error is only logged once");
    g_Console.Error = 0;
    Mouse_Start();
    Check(g_Console.Memory != nullptr && Read().Mouse == MouseSide_None, "it tries again");

    // the merged one is first
    SetPosition(0, 1, 960, 540);
    SetPosition(3, 2, 960, 540, 1);
    SetPosition(4, 4, 960, 540, 1);
    Read();
    SetPosition(3, 2, 23, 23, 1);
    Check(Read().Mouse == MouseSide_None, "a joy-con that was just detached jumps, but it's no mouse");
    SetPosition(0, 1, 500, 500);
    Check(Read().Mouse == MouseSide_None, "only the pointers of the joy-cons count");
    SetPosition(3, 2, 1920 / 4, 1080 / 4);
    InputState in = Read();
    Check(in.Mouse == MouseSide_Left && in.MouseX == 320 && in.MouseY == 180, "moving the left one on a surface turns it on");
    SetPosition(4, 4, 966, 540);
    Check(Read().Mouse == MouseSide_Left, "the right one lies next to it");
    SetPosition(4, 4, 900, 540);
    in = Read();
    Check(in.Mouse == MouseSide_Right && in.MouseX == 600, "until it moves");
    SetPosition(3, 2, 900, 900);
    SetPosition(4, 4, 903, 540);
    Check(Read().Mouse == MouseSide_Right, "if both move, the one that was used stays");
    for (int i = 0; i < 200; i++)
        in = Read({ .Buttons = HidNpadButton_ZR });
    Check(in.Mouse == MouseSide_Right && in.Buttons == HidNpadButton_ZR, "it stays while a button is held");
    static constexpr u64 stick_up = 1 << 21, side_button = 1 << 26;
    for (int i = 0; i < 200; i++)
        in = Read({ .Buttons = stick_up | side_button, .StickR = { 0, JOYSTICK_MAX } });
    Check(in.Mouse == MouseSide_Right, "and while its stick scrolls");
    Check(Read({ .Buttons = HidNpadButton_ZR | HidNpadButton_A }).Mouse == MouseSide_None, "other buttons turn it off");

    // the left hand uses the d-pad, the right one rests on the mouse
    bool is_off = true;
    for (int i = 0; i < 50; i++)
    {
        SetPosition(4, 4, 903 + i, 540);
        is_off &= Read({ .Buttons = i % 10 < 5 ? (u64)HidNpadButton_Down : 0 }).Mouse == MouseSide_None;
    }
    Check(is_off, "then a small movement doesn't bring it back");
    SetPosition(4, 4, 1100, 540);
    Check(Read().Mouse == MouseSide_Right && Read({ .StickL = { 0, JOYSTICK_MAX } }).Mouse == MouseSide_None, "but a larger one, and the other stick turns it off too");
    SetPosition(4, 4, 900, 540);
    Check(Read({ .Touching = true }).Mouse == MouseSide_None, "touching is stronger");
    SetPosition(4, 4, 1100, 540);
    in = Read();
    Write<u8>(4 * 0x10 + 8, 0);
    Check(in.Mouse == MouseSide_Right && Read().Mouse == MouseSide_None, "a joy-con can disconnect");

    Mouse_Stop();
    Check(g_Console.Memory == nullptr && Read().Mouse == MouseSide_None, "it's off after the menu closed");
    g_Console.IsReturned = false;
    Mouse_Start();
    g_Console.IsReturned = true;
    Mouse_Start();
    Check(g_Console.Memory != nullptr && g_Console.OpenHandles == 0, "it waits until the console gave the memory back");
    Mouse_Stop();
    return CheckResult();
}
