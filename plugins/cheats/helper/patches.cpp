#include "patches.h"
#include <kaihen.h>
#include <algorithm>

static constexpr u32 MaxCount = 1024;

// an instruction
struct Patch
{
    u64 Address;
    u32 Original, Wanted;
    u32 Cheats[4]; // the last one that wrote each byte
    bool IsShared; // several cheats wrote it
    bool IsHook;   // a jump to other changed code, or changed right next to one
};

static struct
{
    Service Ro;
    Result  Error;
    Result  WriteError; // of a cheat
    bool    IsFull;
    u32     Count;
    Patch   List[MaxCount];
} g_Patches;

void Patches_Init(Service ro, Result error)
{
    g_Patches.Ro = ro;
    g_Patches.Error = error;
}

static Patch* Find(u64 address)
{
    for (u32 i = 0; i < g_Patches.Count; i++)
        if (g_Patches.List[i].Address == address)
            return &g_Patches.List[i];
    return nullptr;
}

void Patches_Fail(Result error) { g_Patches.WriteError = error; }

void Patches_Restore(bool (*is_on)(u32 cheat))
{
    g_Patches.WriteError = 0;
    // the others that wrote it may still jump to it, but those that wait for a button don't write it again now.
    // so all start from the beginning, without their jumps
    const bool all = std::any_of(g_Patches.List, g_Patches.List + g_Patches.Count, [=](const Patch& patch)
    {
        return patch.IsShared && !std::all_of(patch.Cheats, patch.Cheats + 4, is_on);
    });
    for (u32 i = 0; i < g_Patches.Count; i++)
    {
        Patch& patch = g_Patches.List[i];
        for (int j = 0; j < 4; j++)
            if (all || !is_on(patch.Cheats[j]))
                ((u8*)&patch.Wanted)[j] = ((const u8*)&patch.Original)[j];
        patch.IsShared &= !all;
    }
}

void Patches_Write(u64 address, u64 value, u32 size, u32 cheat)
{
    for (u32 i = 0; i < size; i++)
    {
        const u64 start = (address + i) & ~3ull;
        Patch* patch = Find(start);
        if (patch == nullptr)
        {
            if (g_Patches.Count == MaxCount)
            {
                g_Patches.IsFull = true;
                return;
            }
            const u32 original = *(const volatile u32*)start;
            patch = &g_Patches.List[g_Patches.Count++];
            *patch = { start, original, original, { cheat, cheat, cheat, cheat }, false, false };
        }
        ((u8*)&patch->Wanted)[address + i - start] = value >> 8 * i;
        u32& last = patch->Cheats[address + i - start];
        patch->IsShared |= last != cheat;
        last = cheat;
    }
}

static u32 GetCode(const Patch& patch) { return *(const volatile u32*)patch.Address; }

// if it's a jump to other code that is changed too. where the game has zeros it never runs, so what is written there is only a part of such code
static bool IsJump(const Patch& patch, u32 code)
{
    if (patch.Original == 0 || (code & 0x7C000000) != 0x14000000) // b or bl
        return false;
    const u64 target = patch.Address + ((s32)(code << 6) >> 4);
    if (Find(target) == nullptr)
        return false;
    // such code can also be where the game has a function that it never uses. then it has jumps inside of itself
    for (u64 address = patch.Address; address != target; address += address < target ? 4 : -4)
        if (const Patch* const next = Find(address); next == nullptr || next->Original == 0)
            return true;
    return false;
}

// finds the jumps, with what is changed right next to them
static void FindHooks()
{
    for (u32 i = 0; i < g_Patches.Count; i++)
        g_Patches.List[i].IsHook = false;
    for (u32 i = 0; i < g_Patches.Count; i++)
    {
        Patch& patch = g_Patches.List[i];
        if (!IsJump(patch, GetCode(patch)) && !IsJump(patch, patch.Wanted))
            continue;
        patch.IsHook = true;
        for (const int step : { -4, 4 })
            for (Patch* next = Find(patch.Address + step); next != nullptr && next->Original != 0 && !next->IsHook; next = Find(next->Address + step))
                next->IsHook = true;
    }
}

static Result WriteCode()
{
    u32 change_count = 0;
    bool is_replaced = false;
    for (u32 i = 0; i < g_Patches.Count; i++)
        if (const Patch& patch = g_Patches.List[i]; GetCode(patch) != patch.Wanted)
        {
            change_count++;
            // like from x2 to x4 of the same cheat. then all jumps have to go for a moment, also those that stay the same
            is_replaced |= GetCode(patch) != patch.Original && patch.Wanted != patch.Original;
        }
    if (change_count == 0)
        return 0;
    if (R_FAILED(g_Patches.Error))
        return g_Patches.Error;
    FindHooks();

    // the game can run into code while only a part of it is there. so what jumps to it goes first and comes last
    enum { Stage_OldHooks, Stage_Code, Stage_NewHooks, Stage_COUNT };
    KaihenCodeWrite writes[KAIHEN_CODE_WRITE_MAX_RANGES];
    static u32 values[MaxCount];
    u32 write_count = 0, value_count = 0;
    const auto send = [&]
    {
        const Result rc = write_count != 0 ? kaihenWriteCode(&g_Patches.Ro, writes, write_count, values, value_count * sizeof(values[0]), nullptr) : 0;
        write_count = value_count = 0;
        return rc;
    };
    // a single instruction changes at once
    for (int stage = change_count == 1 ? Stage_Code : Stage_OldHooks; stage < Stage_COUNT; stage++)
    {
        for (u32 i = 0; i < g_Patches.Count; i++)
        {
            const Patch& patch = g_Patches.List[i];
            const u32 now = GetCode(patch), value = stage == Stage_OldHooks ? patch.Original : patch.Wanted;
            if (now == value || patch.IsHook != (stage != Stage_Code) || (now == patch.Wanted && !is_replaced))
                continue;
            // instructions that follow each other have to change at once
            if (write_count != 0 && writes[write_count - 1].address + writes[write_count - 1].size == patch.Address)
                writes[write_count - 1].size += sizeof(value);
            else
            {
                if (write_count == KAIHEN_CODE_WRITE_MAX_RANGES)
                    if (const Result rc = send(); R_FAILED(rc))
                        return rc;
                writes[write_count++] = { patch.Address, sizeof(value), 0 };
            }
            values[value_count++] = value;
        }
        const bool has_changes = write_count != 0;
        if (const Result rc = send(); R_FAILED(rc))
            return rc;
        // the game can still be in the code that they jumped to, so that stays until the next time
        if (stage == Stage_OldHooks && has_changes)
            return 0;
    }
    return 0;
}

Result Patches_Apply()
{
    // a part of a cheat could crash the game, so then it only has its own code
    const bool is_full = g_Patches.IsFull;
    for (u32 i = 0; is_full && i < g_Patches.Count; i++)
        g_Patches.List[i].Wanted = g_Patches.List[i].Original;
    const Result rc = WriteCode();
    if (R_FAILED(rc))
        return rc;
    // the others are the game's own again
    u32 count = 0;
    for (u32 i = 0; i < g_Patches.Count; i++)
        if (const Patch& patch = g_Patches.List[i]; patch.Wanted != patch.Original || GetCode(patch) != patch.Original)
            g_Patches.List[count++] = patch;
    g_Patches.Count = count;
    g_Patches.IsFull = false;
    return is_full ? MAKERESULT(Module_Libnx, LibnxError_OutOfMemory) : g_Patches.WriteError;
}
