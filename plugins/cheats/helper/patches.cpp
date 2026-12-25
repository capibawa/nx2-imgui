#include "patches.h"
#include <kaihen.h>

static constexpr u32 MaxCount = 1024;

// an instruction
struct Patch
{
    u64 Address;
    u32 Original, Wanted;
    u32 Cheats[4]; // the last one that wrote each byte
};

static struct
{
    Service Ro;
    Result  Error;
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

void Patches_Restore(bool (*is_on)(u32 cheat))
{
    for (u32 i = 0; i < g_Patches.Count; i++)
    {
        Patch& patch = g_Patches.List[i];
        for (int j = 0; j < 4; j++)
            if (!is_on(patch.Cheats[j]))
                ((u8*)&patch.Wanted)[j] = ((const u8*)&patch.Original)[j];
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
            *patch = { start, original, original, { cheat, cheat, cheat, cheat } };
        }
        ((u8*)&patch->Wanted)[address + i - start] = value >> 8 * i;
        patch->Cheats[address + i - start] = cheat;
    }
}

// jumps to other code that is changed too. where the game has zeros it never runs, so what is written there is only a part of such code
static bool IsHook(const Patch& patch, u32 code)
{
    return patch.Original != 0 && (code & 0x7C000000) == 0x14000000 && Find(patch.Address + ((s32)(code << 6) >> 4)) != nullptr; // b or bl
}

static Result WriteCode()
{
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
    for (int stage = 0; stage < Stage_COUNT; stage++)
    {
        for (u32 i = 0; i < g_Patches.Count; i++)
        {
            const Patch& patch = g_Patches.List[i];
            const u32 now = *(const volatile u32*)patch.Address, value = stage == Stage_OldHooks ? patch.Original : patch.Wanted;
            if (now == patch.Wanted || now == value || (stage == Stage_OldHooks && !IsHook(patch, now)) || (stage == Stage_Code && IsHook(patch, patch.Wanted)))
                continue;
            if (R_FAILED(g_Patches.Error))
                return g_Patches.Error;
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
        if (const Result rc = send(); R_FAILED(rc))
            return rc;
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
        if (g_Patches.List[i].Wanted != g_Patches.List[i].Original)
            g_Patches.List[count++] = g_Patches.List[i];
    g_Patches.Count = count;
    g_Patches.IsFull = false;
    return is_full ? MAKERESULT(Module_Libnx, LibnxError_OutOfMemory) : 0;
}
