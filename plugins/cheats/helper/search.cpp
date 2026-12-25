#include "search.h"
#include "codes.h"
#include "matches.h"
#include <string.h>
#include <type_traits>

// small, because the game crashes if it gives back the chunk that is searched right now
static constexpr u64 ChunkSize = 0x4000;
static constexpr u64 EditInterval = 0x4000000; // of searched memory
static constexpr int BlockSize = 64;

struct Region
{
    u64 Start, End;
    bool Contains(u64 address, u64 size) const { return address >= Start && address < End && size <= End - address; }
};

static struct
{
    CheatCommand Command;
    CheatType    Type; // of the matches
    int          Current;
    Matches      Lists[2]; // one is read while the other one is written
} g_Search;

// the next region, or false at the end. it's empty if the game doesn't keep values there
static bool GetRegion(const CheatLink* link, u64 address, Region* out)
{
    MemoryInfo info;
    u32 page;
    if (R_FAILED(svcQueryMemory(&info, &page, address)) || info.addr + info.size <= address)
        return false;
    const bool is_data = info.type == MemType_Heap || info.type == MemType_CodeMutable || info.type == MemType_ModuleCodeMutable;
    *out = { info.addr, info.addr + info.size };
    const bool is_own = out->Contains((u64)link, 1) || out->Contains((u64)&g_Search, 1);
    if (!is_data || is_own || (info.perm & Perm_Rw) != Perm_Rw || (info.attr & MemAttr_IsUncached) != 0)
        out->Start = out->End;
    return true;
}

// 0 if it's gone
static u32 Read(const CheatLink* link, u64 address, CheatType type)
{
    Region region;
    const u32 size = GetTypeSize(type);
    u32 value = 0;
    if (GetRegion(link, address, &region) && region.Contains(address, size))
        memcpy(&value, (const void*)address, size);
    return value;
}

static void Write(const CheatLink* link, const CheatEdit& edit)
{
    Region region;
    const u32 size = GetTypeSize(edit.Type);
    if (edit.Address % size != 0 || !GetRegion(link, edit.Address, &region) || !region.Contains(edit.Address, size))
        return;
    // the game must not see half of it
    if (size == 1)
        *(volatile u8*)edit.Address = edit.Value;
    else if (size == 2)
        *(volatile u16*)edit.Address = edit.Value;
    else
        *(volatile u32*)edit.Address = edit.Value;
}

static bool GetCommand(const CheatLink* link)
{
    const u32 sequence = __atomic_load_n(&link->Command.Sequence, __ATOMIC_ACQUIRE);
    if (sequence == g_Search.Command.Sequence || (sequence & 1) != 0)
        return false;
    CheatCommand command;
    memcpy(&command, &link->Command, sizeof(command));
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (__atomic_load_n(&link->Command.Sequence, __ATOMIC_RELAXED) != sequence)
        return false;
    g_Search.Command = command;
    return true;
}

static void UpdateEdits(CheatLink* link)
{
    GetCommand(link);
    for (int i = 0; i < CheatEditCount; i++)
    {
        const CheatEdit& edit = g_Search.Command.Edits[i];
        if (edit.Address == 0 || edit.Type >= CheatType_COUNT)
            continue;
        u32& write_id = link->Status.EditWriteIds[i];
        if (edit.Frozen || edit.WriteId != write_id)
            Write(link, edit);
        link->Status.EditValues[i] = Read(link, edit.Address, edit.Type);
        __atomic_store_n(&write_id, edit.WriteId, __ATOMIC_RELEASE);
    }
}

static void UpdateView(CheatLink* link)
{
    const u64 address = g_Search.Command.ViewAddress;
    CheatView& view = link->View;
    if (view.Address != address)
    {
        // the plugin may want the last ones again while they are replaced
        __atomic_store_n(&view.Address, 0, __ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_RELEASE);
    }
    if (address == 0)
        return;
    Region region;
    u32 readable = 0;
    for (int i = 0; i < CheatViewSize / CheatViewPart; i++)
    {
        const u64 part = address + i * CheatViewPart;
        if (!GetRegion(link, part, &region) || !region.Contains(part, CheatViewPart))
            continue;
        memcpy(&view.Bytes[i * CheatViewPart], (const void*)part, CheatViewPart);
        readable |= 1 << i;
    }
    view.Readable = readable;
    __atomic_store_n(&view.Address, address, __ATOMIC_RELEASE);
}

static MatchWriter Start(bool has_values, u32 value)
{
    g_Search.Current ^= 1;
    Matches& list = g_Search.Lists[g_Search.Current];
    list.Reset(GetTypeSize(g_Search.Type), has_values, value);
    return { list };
}

template<typename T, typename Test>
static void SearchChunk(u64 address, u64 size, Test test, MatchWriter& out, u32* total)
{
    const T* values = (const T*)address;
    const u64 count = size / sizeof(T);
    for (u64 i = 0; i < count; i += BlockSize)
    {
        const u64 n = count - i < BlockSize ? count - i : BlockSize;
        // most blocks have nothing, and this part is fast
        std::conditional_t<sizeof(T) == 1, u8, u32> found = 0; // single bytes are much slower with a larger one
        for (u64 j = 0; j < n; j++)
            found |= test(values[i + j]);
        for (u64 j = 0; found && j < n; j++)
        {
            const T value = values[i + j];
            if (!test(value))
                continue;
            ++*total;
            u32 bits = 0;
            memcpy(&bits, &value, sizeof(value));
            out.Add(address + (i + j) * sizeof(T), bits);
        }
    }
}

// games show 12 for 12.7, so whole numbers don't have to match exactly
static auto GetFloatTest(u32 bits)
{
    float wanted;
    memcpy(&wanted, &bits, sizeof(wanted));
    const float range = wanted == __builtin_floorf(wanted) ? 1.0f : 0.01f;
    return [=](float value) { return __builtin_fabsf(value - wanted) < range; };
}

static void SearchAll(CheatLink* link, CheatType type, u32 wanted)
{
    u32 total = 0;
    u64 address = 0, searched = 0, edits_at = EditInterval;
    const u32 id = g_Search.Command.SearchId;
    g_Search.Type = type;
    // the others have exactly the value that was searched
    MatchWriter out = Start(type == CheatType_Float, wanted);
    Region region;
    // asks again for each chunk, the game can give memory back
    while (GetRegion(link, address, &region))
    {
        if (!region.Contains(address, 1))
        {
            address = region.End;
            continue;
        }
        const u64 size = region.End - address < ChunkSize ? region.End - address : ChunkSize;
        switch (type)
        {
        case CheatType_Byte:  SearchChunk<u8>(address, size, [=](u8 value) { return value == (u8)wanted; }, out, &total); break;
        case CheatType_Short: SearchChunk<u16>(address, size, [=](u16 value) { return value == (u16)wanted; }, out, &total); break;
        case CheatType_Float: SearchChunk<float>(address, size, GetFloatTest(wanted), out, &total); break;
        default:              SearchChunk<u32>(address, size, [=](u32 value) { return value == wanted; }, out, &total); break;
        }
        address += size;
        searched += size;
        link->Status.SearchedMb = searched >> 20;
        if (searched >= edits_at)
        {
            UpdateEdits(link);
            UpdateView(link);
            Codes_Update(link);
            edits_at += EditInterval;
        }
        GetCommand(link);
        if (g_Search.Command.SearchId != id)
            break; // started over
    }
    link->Status.MatchCount = total;
}

template<typename T>
static bool IsMatch(CheatSearch search, T value, T old)
{
    switch (search)
    {
    case CheatSearch_Changed:   return value != old;
    case CheatSearch_Unchanged: return value == old;
    case CheatSearch_Increased: return value > old;
    case CheatSearch_Decreased: return value < old;
    default:                    return false;
    }
}

static bool IsMatch(CheatSearch search, CheatType type, u32 value, u32 old, u32 wanted)
{
    if (type == CheatType_Float)
    {
        float a, b;
        memcpy(&a, &value, sizeof(a));
        memcpy(&b, &old, sizeof(b));
        return search == CheatSearch_Value ? GetFloatTest(wanted)(a) : IsMatch(search, a, b);
    }
    if (search == CheatSearch_Value)
        return value == wanted;
    return type == CheatType_Int ? IsMatch(search, (s32)value, (s32)old) : IsMatch(search, value, old);
}

static void SearchMatches(CheatLink* link, CheatSearch search, u32 wanted)
{
    const u32 size = GetTypeSize(g_Search.Type);
    if (size < 4)
        wanted &= (1 << size * 8) - 1;
    MatchReader in = { g_Search.Lists[g_Search.Current] };
    MatchWriter out = Start(search != CheatSearch_Value || g_Search.Type == CheatType_Float, wanted);
    Region region;
    u32 total = 0;
    while (in.Next())
    {
        if (!GetRegion(link, in.Address, &region) || !region.Contains(in.Address, size))
            continue;
        u32 value = 0;
        memcpy(&value, (const void*)in.Address, size);
        if (!IsMatch(search, g_Search.Type, value, in.Value, wanted))
            continue;
        out.Add(in.Address, value);
        total++;
    }
    link->Status.MatchCount = total;
}

void Search_Update(CheatLink* link)
{
    UpdateEdits(link);
    UpdateView(link);
    Codes_Update(link);
    const CheatCommand command = g_Search.Command;
    CheatStatus& status = link->Status;
    const bool is_new = command.SearchId != status.DoneId;
    if (is_new && command.Search == CheatSearch_New && command.Type < CheatType_COUNT)
        SearchAll(link, command.Type, command.Value);
    else if (is_new)
        SearchMatches(link, command.Search, command.Value);
    const Matches& matches = g_Search.Lists[g_Search.Current];
    status.KeptCount = matches.Count;
    MatchReader in = { matches };
    for (int i = 0; i < CheatShownCount && in.Next(); i++)
    {
        status.Shown[i].Address = in.Address;
        status.Shown[i].Value = Read(link, in.Address, g_Search.Type);
    }
    __atomic_store_n(&status.DoneId, command.SearchId, __ATOMIC_RELEASE);
}
