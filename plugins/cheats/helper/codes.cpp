#include "codes.h"
#include "../code_format.h"
#include "keys.h"
#include "patches.h"
#include <algorithm>
#include <string.h>

static constexpr u32 MaxSteps = 4000000; // of a cheat each time, wrong ones can loop forever
static constexpr u32 NoCode = 0x20000000; // the end of a condition, does nothing without one
static constexpr int RegisterCount = 16;

static struct
{
    u32  Sequence;
    u32  WordCount;
    u32  Words[CheatWordCount];
    u64  Bases[5]; // what addresses count from: main, heap, alias, aslr, and 0 for complete ones
    u32  Cheat;    // the id of the one that is running
    u64  Keys, LastKeys;
    // these are for one time through all codes
    u64  Registers[RegisterCount], Saved[RegisterCount];
} g_Codes;

static constexpr u64 Trim(u64 value, u32 size) { return size == 8 ? value : value & ((1ull << size * 8) - 1); }

static bool FindMemory(u64 address, u32 size, MemoryInfo* out)
{
    u32 page;
    return R_SUCCEEDED(svcQueryMemory(out, &page, address)) && address - out->addr < out->size && size <= out->size - (address - out->addr) &&
        (out->perm & Perm_R) != 0 && (out->attr & MemAttr_IsUncached) == 0;
}

// the bytes that aren't read stay as they are in value, like in atmosphère. all of them if there's nothing
static u64 Read(u64 address, u32 size, u64 value = 0)
{
    MemoryInfo info;
    if (FindMemory(address, size, &info))
        memcpy(&value, (const void*)address, size);
    return value;
}

static void Write(u64 address, u64 value, u32 size)
{
    MemoryInfo info = {};
    if (!FindMemory(address, size, &info))
    {
        // some switch 2 games can't read their own code
        if ((info.perm & Perm_Rx) == Perm_X)
            Patches_Fail(MAKERESULT(Module_Libnx, LibnxError_NotFound));
        return;
    }
    if ((info.perm & Perm_W) == 0)
    {
        if (info.type == MemType_CodeStatic)
            Patches_Write(address, value, size, g_Codes.Cheat);
    }
    else if (address % size != 0)
        memcpy((void*)address, &value, size);
    // the game must not see half of it
    else if (size == 1)
        *(volatile u8*)address = value;
    else if (size == 2)
        *(volatile u16*)address = value;
    else if (size == 4)
        *(volatile u32*)address = value;
    else
        *(volatile u64*)address = value;
}

static bool Compare(u32 condition, u64 a, u64 b)
{
    switch (condition)
    {
    case 1:  return a > b;
    case 2:  return a >= b;
    case 3:  return a < b;
    case 4:  return a <= b;
    case 5:  return a == b;
    default: return a != b;
    }
}

template<typename T> static u64 CalculateFloat(u32 operation, u64 left, u64 right)
{
    T a, b;
    memcpy(&a, &left, sizeof(a));
    memcpy(&b, &right, sizeof(b));
    a = operation == 10 ? a + b : operation == 11 ? a - b : operation == 12 ? a * b : a / b;
    u64 result = 0;
    memcpy(&result, &a, sizeof(a));
    return result;
}

static u64 Calculate(u32 operation, u32 size, u64 a, u64 b)
{
    u64 result;
    switch (operation)
    {
    case 0:  result = a + b; break;
    case 1:  result = a - b; break;
    case 2:  result = a * b; break;
    case 3:  result = a << b % 64; break;
    case 4:  result = a >> b % 64; break;
    case 5:  result = a & b; break;
    case 6:  result = a | b; break;
    case 7:  result = ~a; break;
    case 8:  result = a ^ b; break;
    case 9:  result = a; break;
    default: result = size == 8 ? CalculateFloat<double>(operation, a, b) : CalculateFloat<float>(operation, a, b); break;
    }
    return Trim(result, size);
}

struct Cheat
{
    const u32* Words;
    u32        Count;
    u32        Position = 0;
    u32        LoopStarts[RegisterCount] = {};

    bool Run();
    void Step();
    u32  Next() { return Words[Position++]; }
    u64  NextValue(u32 size) { const u64 first = Next(); return size == 8 ? first << 32 | Next() : first; }
    // the lowest digits of the first word are the highest of the offset
    u64  NextOffset(u32 word, u32 digits) { return (u64)(word & ((1 << digits * 4) - 1)) << 32 | Next(); }
    bool Check(u32 word);
    void Skip(bool stops_at_else);
};

// from inside of a condition to behind its end
void Cheat::Skip(bool stops_at_else)
{
    for (int depth = 1; depth != 0 && Position < Count;)
    {
        const u32 word = Words[Position];
        Position += GetCodeLength(word);
        if (IsCondition(word))
            depth++;
        else if (GetDigit(word, 0) == 2 && GetDigit(word, 1) == 0)
            depth--;
        else if (GetDigit(word, 0) == 2 && depth == 1 && stops_at_else)
            return;
    }
}

bool Cheat::Check(u32 word)
{
    u64* const registers = g_Codes.Registers;
    switch (word >> 24)
    {
    case 0xC0:
    {
        const u32 size = GetDigit(word, 2), x = GetDigit(word, 6), y = GetDigit(word, 7);
        u64 other = 0;
        switch (GetDigit(word, 5))
        {
        case 0: other = Read(g_Codes.Bases[x] + NextOffset(word, 1), size); break;
        case 1: other = Read(g_Codes.Bases[x] + registers[y], size); break;
        case 2: other = Read(registers[x] + NextOffset(word, 1), size); break;
        case 3: other = Read(registers[x] + registers[y], size); break;
        case 4: other = NextValue(size); break;
        case 5: other = registers[x]; break;
        }
        return Compare(GetDigit(word, 3), Trim(registers[GetDigit(word, 4)], size), Trim(other, size));
    }
    case 0xC4:
    {
        const u64 keys = NextValue(8);
        const bool repeats = GetDigit(word, 2) != 0;
        return (g_Codes.Keys & keys) == keys && (repeats || (g_Codes.LastKeys & keys) != keys);
    }
    }
    if (GetDigit(word, 0) == 8)
    {
        const u32 keys = word & 0xFFFFFFF;
        return (g_Codes.Keys & keys) == keys;
    }
    const u32 size = GetDigit(word, 1);
    u64 address = g_Codes.Bases[GetDigit(word, 2)] + NextOffset(word, 2);
    if (GetDigit(word, 4) == 1)
        address += registers[GetDigit(word, 5)];
    return Compare(GetDigit(word, 3), Read(address, size), Trim(NextValue(size), size));
}

static void MoveRegister(u32 operation, u32 to, u32 from)
{
    switch (operation)
    {
    case 0: g_Codes.Registers[to] = g_Codes.Saved[from]; break;
    case 1: g_Codes.Saved[to] = g_Codes.Registers[from]; break;
    case 2: g_Codes.Saved[to] = 0; break;
    case 3: g_Codes.Registers[to] = 0; break;
    }
}

void Cheat::Step()
{
    u64* const registers = g_Codes.Registers;
    const u32 word = Next();
    if (IsCondition(word))
    {
        if (!Check(word))
            Skip(true);
        return;
    }
    const u32 size = GetDigit(word, 1);
    u64& target = registers[GetDigit(word, 3)]; // most codes change this one
    switch (GetDigit(word, 0))
    {
    case 0x0:
    {
        const u64 address = g_Codes.Bases[GetDigit(word, 2)] + target + NextOffset(word, 2);
        Write(address, NextValue(size), size);
        break;
    }
    case 0x2:
        if (size == 1)
            Skip(false);
        break;
    case 0x3:
    {
        u32& loop_start = LoopStarts[GetDigit(word, 3)];
        if (size == 0)
        {
            target = Next();
            loop_start = Position;
        }
        else if (target > 1 && loop_start != 0)
        {
            target--;
            Position = loop_start;
        }
        else
            target = 0;
        break;
    }
    case 0x4: target = NextValue(8); break;
    case 0x5:
    {
        const u32 other = GetDigit(word, 5);
        const u64 base = g_Codes.Bases[GetDigit(word, 2)], offset = NextOffset(word, 2);
        const u64 bases[] = { base, target, registers[other], base + registers[other] };
        target = Read(bases[GetDigit(word, 4)] + offset, size, target);
        break;
    }
    case 0x6:
    {
        const u64 address = target + (GetDigit(word, 5) != 0 ? registers[GetDigit(word, 6)] : 0);
        Write(address, NextValue(8), size);
        if (GetDigit(word, 4) != 0)
            target += size;
        break;
    }
    case 0x7: target = Calculate(GetDigit(word, 4), size, target, Next()); break;
    case 0x9:
    {
        const u64 right = GetDigit(word, 5) == 0 ? registers[GetDigit(word, 6)] : NextValue(size);
        target = Calculate(GetDigit(word, 2), size, registers[GetDigit(word, 4)], right);
        break;
    }
    case 0xA:
    {
        const u32 offset = GetDigit(word, 5), x = GetDigit(word, 6);
        u64 address = offset != 4 ? target : 0;
        if (offset == 1)
            address += registers[x];
        if (offset >= 3)
            address += g_Codes.Bases[x];
        if (offset == 2 || offset >= 4)
            address += NextOffset(word, 1);
        Write(address, registers[GetDigit(word, 2)], size);
        if (GetDigit(word, 4) != 0)
            target += size;
        break;
    }
    case 0xC:
        if (size == 1)
            MoveRegister(GetDigit(word, 6), GetDigit(word, 3), GetDigit(word, 5));
        else if (size == 2)
        {
            for (int i = 0; i < RegisterCount; i++)
                if (word >> i & 1)
                    MoveRegister(GetDigit(word, 2), i, i);
        }
        // these are for programs like edizon to write to. nothing does it here
        else if ((word >> 4 & 0xFF) < 0x80)
            registers[GetDigit(word, 7)] = 0;
        break;
    case 0xF: // pauses the game, or writes a log. can't be done from inside of it
        Position += GetCodeLength(word) - 1;
        break;
    }
}

// false if it doesn't end
bool Cheat::Run()
{
    for (u32 i = 0; i < MaxSteps && Position < Count; i++)
        Step();
    return Position >= Count;
}

static bool GetCodes(const CheatLink* link)
{
    const CheatCodes& codes = link->Codes;
    const u32 sequence = __atomic_load_n(&codes.Sequence, __ATOMIC_ACQUIRE);
    if (sequence == g_Codes.Sequence || (sequence & 1) != 0)
        return false;
    g_Codes.WordCount = codes.WordCount;
    g_Codes.Bases[0] = codes.MainAddress;
    memcpy(g_Codes.Words, codes.Words, g_Codes.WordCount * sizeof(u32));
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (__atomic_load_n(&codes.Sequence, __ATOMIC_RELAXED) != sequence)
    {
        // the next ones are on their way. until then, nothing runs and changed code stays
        g_Codes.WordCount = 0;
        return false;
    }
    g_Codes.Sequence = sequence;
    return true;
}

static bool IsOn(u32 cheat)
{
    for (u32 i = 0; i < g_Codes.WordCount; i += 2 + g_Codes.Words[i + 1])
        if (g_Codes.Words[i] == cheat)
            return true;
    return false;
}

void Codes_Update(CheatLink* link)
{
    if (GetCodes(link))
    {
        // where atmosphère starts to count
        static constexpr u32 regions[] = { InfoType_HeapRegionAddress, InfoType_AliasRegionAddress, InfoType_AslrRegionAddress };
        for (int i = 0; i < 3; i++)
            svcGetInfo(&g_Codes.Bases[1 + i], regions[i], CUR_PROCESS_HANDLE, 0);
        Patches_Restore(IsOn);
        link->Status.StoppedId = 0;
    }
    memset(g_Codes.Registers, 0, sizeof(g_Codes.Registers));
    memset(g_Codes.Saved, 0, sizeof(g_Codes.Saved));
    g_Codes.LastKeys = g_Codes.Keys;
    g_Codes.Keys = g_Codes.WordCount != 0 ? Keys_Read() : 0;
    for (u32 i = 0; i < g_Codes.WordCount;)
    {
        g_Codes.Cheat = g_Codes.Words[i++];
        const u32 count = g_Codes.Words[i++];
        // or it would slow down all others, until the plugin sends new codes
        if (!Cheat{ g_Codes.Words + i, count }.Run())
        {
            std::fill_n(g_Codes.Words + i, count, NoCode);
            link->Status.StoppedId = g_Codes.Cheat;
        }
        i += count;
    }
    link->Status.CodesError = Patches_Apply();
}
