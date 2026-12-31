#include "nx2-imgui/hooks.h"
#include "nx2-imgui/overlay.h"
#include "service.h"
#include <kaihen.h>
#include <string.h>

// code for a hook. kaihen writes it, as a module can't write code
struct Slot
{
    u64 Replacement;
    u32 Load, Jump;  // to the replacement, which can be too far away for a single jump
    u32 Original[3]; // the function's first instruction, moved here, and jumps to go on in the function
    u32 End;
};
// ldr x17, Replacement; br x17. functions expect that a call changes x17
static constexpr u32 LoadReplacement = 0x58FFFFD1, JumpToIt = 0xD61F0220, Break = 0xD4200000;

enum { MaxHooks = 128 };
asm(R"(
    .pushsection .text.g_Slots, "ax"
    .balign 16
    .global g_Slots
    .hidden g_Slots
g_Slots:
    .zero 128 * 32
    .popsection
)");
extern "C" __attribute__((visibility("hidden"))) Slot g_Slots[MaxHooks];
static_assert(sizeof(Slot) == 32);

struct Change
{
    const Slot* To;
    // what kaihen gets, in this order
    struct
    {
        Slot Code;
        u32  Before, After; // the function's first instruction
    } Data;
};
static_assert(sizeof(Change::Data) == 40);

// the first module is the loader, and the second one the game's own code
MemoryInfo Code_GetMain()
{
    MemoryInfo region = {}, code = {};
    u32 page;
    int modules = 0;
    for (u64 address = 0; R_SUCCEEDED(svcQueryMemory(&region, &page, address)); address = region.addr + region.size)
    {
        const bool is_code = region.type == MemType_CodeStatic && (region.perm & Perm_X) != 0;
        // changed code can be a region of its own
        if (is_code && modules != 0 && region.addr == code.addr + code.size)
        {
            code.size += region.size;
            code.perm &= region.perm;
        }
        else if (modules == 2)
            return code;
        else if (is_code)
        {
            code = region;
            modules++;
        }
        if (region.addr + region.size <= address)
            break;
    }
    return modules == 2 ? code : MemoryInfo{};
}

// some switch 2 games can't read their own code
static bool CanRead(const MemoryInfo& main)
{
    if ((main.perm & Perm_R) == 0)
        Overlay_Log("the game can't read its own code");
    return (main.perm & Perm_R) != 0;
}

void* Code_At(u64 offset, u32 expected)
{
    const MemoryInfo main = Code_GetMain();
    if (offset % 4 != 0 || offset >= main.size)
    {
        Overlay_Log("0x%lx isn't in the game's code", (unsigned long)offset);
        return nullptr;
    }
    u32* code = (u32*)(main.addr + offset);
    if (expected != 0 && !CanRead(main))
        return nullptr;
    if (expected != 0 && *code != expected)
    {
        Overlay_Log("the game has %08x at 0x%lx instead of %08x", *code, (unsigned long)offset, expected);
        return nullptr;
    }
    return code;
}

// ---- patterns

struct Pattern { u32 Values[32], Masks[32]; int Size; }; // in instructions

static int GetDigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c |= 0x20;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static bool ReadPattern(Pattern* out, const char* text)
{
    *out = {};
    int size = 0;
    for (; *text != 0; text++)
    {
        if (*text == ' ')
            continue;
        if (size == sizeof(out->Values))
            return false;
        const int i = size / 4, shift = size % 4 * 8;
        const bool is_any = text[0] == '?' && text[1] == '?';
        const int high = GetDigit(text[0]), low = high >= 0 ? GetDigit(text[1]) : -1;
        if (!is_any && low < 0)
            return false;
        if (!is_any)
        {
            out->Values[i] |= (u32)(high << 4 | low) << shift;
            out->Masks[i] |= 0xFFu << shift;
        }
        text++;
        size++;
    }
    out->Size = (size + 3) / 4;
    return size > 0;
}

static bool IsAt(const Pattern& pattern, const u32* code)
{
    for (int i = 0; i < pattern.Size; i++)
        if ((code[i] & pattern.Masks[i]) != pattern.Values[i])
            return false;
    return true;
}

void* Code_Find(const char* text)
{
    Pattern pattern;
    if (!ReadPattern(&pattern, text))
    {
        Overlay_Log("invalid pattern, or longer than 128 bytes: %.40s", text);
        return nullptr;
    }
    const MemoryInfo main = Code_GetMain();
    if (!CanRead(main))
        return nullptr;
    const u32* code = (const u32*)main.addr, *found = nullptr;
    int count = 0;
    for (u64 left = main.size / 4; left >= (u64)pattern.Size; left--, code++)
        if (IsAt(pattern, code))
        {
            found = code;
            count++;
        }
    if (count == 1)
        return (void*)found;
    Overlay_Log("%d places in the game's code have %.40s", count, text);
    return nullptr;
}

// ---- hooks

// b reaches 128 MB in both directions
static bool MakeJump(u32* out, u64 from, u64 to)
{
    const s64 distance = (s64)(to - from);
    *out = 0x14000000 | (distance >> 2 & 0x3FFFFFF);
    return distance >= -0x8000000 && distance < 0x8000000;
}

// a signed number inside of an instruction
static s64 GetNumber(u32 code, int first_bit, int bits) { return (s64)((u64)code << (64 - first_bit - bits)) >> (64 - bits); }

static constexpr const char* TooFar = "there's no space for it close to the function";

// code that does the same as the function's first instruction, and then goes on with the second one. says why it can't, or null
static const char* MoveInstruction(u32 (&out)[3], u64 from, u64 to)
{
    const u32 code = *(const u32*)from;
    if ((code & 0xFC000000) == 0x14000000) // b
        return MakeJump(&out[0], to, from + GetNumber(code, 0, 26) * 4) ? nullptr : TooFar;

    out[0] = code;
    const bool is_test = (code & 0x7E000000) == 0x36000000; // tbz and tbnz
    if (is_test || (code & 0x7E000000) == 0x34000000 || (code & 0xFF000000) == 0x54000000) // cbz and cbnz, b.cond
    {
        // over the first jump, to one that goes further
        const int bits = is_test ? 14 : 19;
        out[0] = (code & ~(((1u << bits) - 1) << 5)) | 2 << 5;
        if (!MakeJump(&out[2], to + 8, from + GetNumber(code, 5, bits) * 4))
            return TooFar;
    }
    else if ((code & 0x9F000000) == 0x90000000) // adrp
    {
        const s64 pages = GetNumber(code, 5, 19) * 4 + (code >> 29 & 3) + (s64)(from >> 12) - (s64)(to >> 12);
        if (pages < -0x100000 || pages >= 0x100000)
            return TooFar;
        out[0] = (code & 0x9F00001F) | (u32)(pages & 3) << 29 | (u32)(pages >> 2 & 0x7FFFF) << 5;
    }
    // bl, adr, and loads from an address next to the code
    else if ((code & 0xFC000000) == 0x94000000 || (code & 0x9F000000) == 0x10000000 || (code & 0x3B000000) == 0x18000000)
        return "the function's first instruction can't be moved";
    return MakeJump(&out[1], to + 4, from + 4) ? nullptr : TooFar;
}

static const char* MakeChange(Change* out, const Hook& hook, const Slot* slot)
{
    out->To = slot;
    out->Data.Code = { (u64)hook.Replacement, LoadReplacement, JumpToIt, {}, Break };
    out->Data.Before = *(const u32*)hook.Function;
    if (!MakeJump(&out->Data.After, (u64)hook.Function, (u64)&slot->Load))
        return TooFar;
    return MoveInstruction(out->Data.Code.Original, (u64)hook.Function, (u64)slot->Original);
}

// some games have more than 128 MB of data between their code and this module. but the last page of their code has zeros at the
// end. cheats may put code at the start of those, so this begins at the end
static bool IsFree(const MemoryInfo& main, const Slot* slot)
{
    static constexpr Slot zeros = {};
    return (u64)slot - main.addr < main.size && memcmp(slot, &zeros, sizeof(zeros)) == 0;
}

static Slot* FindSpace(const MemoryInfo& main)
{
    Slot* slot = (Slot*)(main.addr + main.size) - 1;
    while ((u64)slot - main.addr < main.size && slot->Load == LoadReplacement && slot->Jump == JumpToIt)
        slot--;
    return slot;
}

static const char* FindProblem(const Hook* hooks, int i)
{
    if (hooks[i].Original != nullptr)
        return "it's already installed";
    for (int other = 0; other < i; other++)
        if (hooks[other].Function == hooks[i].Function)
            return "another hook replaces the same function";
    MemoryInfo region;
    u32 page;
    if (R_FAILED(svcQueryMemory(&region, &page, (u64)hooks[i].Function)) || (region.perm & Perm_R) == 0)
        return "the game can't read the function's code";
    return nullptr;
}

Result Hooks_Install(Hook* hooks, int count)
{
    static Change changes[MaxHooks];
    static Slot* next = g_Slots; // the first one that isn't used
    const MemoryInfo main = Code_GetMain();
    Slot* near = next, *far = (main.perm & Perm_R) != 0 ? FindSpace(main) : nullptr;
    for (int i = 0; i < count; i++)
    {
        // what looked for it said why
        if (hooks[i].Function == nullptr)
            return MAKERESULT(Module_Libnx, LibnxError_NotFound);
        const char* error = i < MaxHooks ? FindProblem(hooks, i) : "there are too many hooks";
        if (error == nullptr)
        {
            error = near < g_Slots + MaxHooks ? MakeChange(&changes[i], hooks[i], near) : TooFar;
            if (error == nullptr)
                near++;
            else if (IsFree(main, far) && (error = MakeChange(&changes[i], hooks[i], far)) == nullptr)
                far--;
        }
        if (error != nullptr)
        {
            Overlay_Log("hook %d: %s", i, error);
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        }
    }

    Service ro;
    Result rc = Service_OpenRo(&ro);
    if (R_FAILED(rc))
        return rc;
    next = near;
    for (int i = 0; i < count && R_SUCCEEDED(rc); i++)
    {
        const Change& change = changes[i];
        // the game can call the function right after the second one
        const KaihenCodeWrite writes[] =
        {
            { (u64)change.To, sizeof(Slot), 0 },
            { (u64)hooks[i].Function, sizeof(change.Data.After), KaihenCodeWriteFlag_CheckExpected },
        };
        hooks[i].Original = (void*)change.To->Original;
        rc = kaihenWriteCode(&ro, writes, 2, &change.Data, sizeof(change.Data), nullptr);
        if (R_FAILED(rc))
        {
            hooks[i].Original = nullptr;
            Overlay_Log("hook %d: kaihen can't change the game's code, 0x%x", i, rc);
        }
    }
    serviceClose(&ro);
    return rc;
}
