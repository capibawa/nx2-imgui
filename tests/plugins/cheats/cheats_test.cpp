// the plugin and its helper, with a fake game between them

#include "cheats.h"
#include "../../check.h"
#include "helper/keys.h"
#include "helper/search.h"
#include "nx2-imgui/game.h"
#include "nx2-imgui/overlay.h"
#include <kaihen.h>
#include <string.h>
#include <vector>

static constexpr u64 Pid = 5;
static constexpr size_t HeapSize = 0x100000;

alignas(0x1000) static u8 g_Heap[HeapSize], g_ReadOnly[0x1000];
static CheatLink g_Link;
static bool g_HasHelper, g_HelperPaused, g_IsUnreachable;
static u64 g_Ns, g_ProgramId = 0x0400000000001000;
static u32 g_LowestValue;
static int g_StartOverIn; // queries

void Overlay_Log(const char*, ...) {}
u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
Result svcGetInfo(u64* out, u32, Handle, u64) { *out = g_ProgramId; return 0; }

Result svcQueryMemory(MemoryInfo* out, u32*, u64 address)
{
    // the plugin can look at any time
    if (g_Link.Status.EditValues[2] < g_LowestValue)
        g_LowestValue = g_Link.Status.EditValues[2];
    if (g_StartOverIn > 0 && --g_StartOverIn == 0)
    {
        g_Link.Command.Value = 1;
        g_Link.Command.SearchId++;
        g_Link.Command.Sequence += 2;
    }
    const MemoryInfo regions[] =
    {
        { (u64)g_Heap, sizeof(g_Heap), MemType_Heap, 0, Perm_Rw },
        { (u64)g_ReadOnly, sizeof(g_ReadOnly), MemType_Heap, 0, Perm_R },
    };
    u64 next = ~0ull;
    for (const MemoryInfo& region : regions)
    {
        if (address >= region.addr && address < region.addr + region.size)
        {
            *out = region;
            return 0;
        }
        if (region.addr > address && region.addr < next)
            next = region.addr;
    }
    *out = { address, next - address, 0, 0, 0 };
    return next == ~0ull ? 1 : 0;
}

// codes_test is for the cheat codes
bool Overlay_OpenSdCard() { return false; }
bool Overlay_ReplaceFile(const char*, const char*, const void*, size_t) { return false; }
u64 Keys_Read() { return 0; }
Result kaihenWriteCode(Service*, const KaihenCodeWrite*, size_t, const void*, size_t, u32*) { return 0; }
std::vector<GameModule> Game::FindModules() { return {}; }
std::vector<u8> Game::ReadBuildId(const GameModule&) { return {}; }

Result Game::Open(u64 pid) { return pid == Pid ? 0 : 1; }
void Game::Close() {}
void Game::Disconnect() {}
u64 Game::Find(u64 magic) { return g_HasHelper && magic == CheatMagic ? (u64)&g_Link : 0; }
bool Game::Read(u64 address, void* out, size_t size)
{
    if (g_IsUnreachable)
        return false;
    memcpy(out, (const void*)address, size);
    return true;
}
bool Game::Write(u64 address, const void* data, size_t size)
{
    if (g_IsUnreachable)
        return false;
    memcpy((void*)address, data, size);
    // the helper can look at any time
    if (!g_HelperPaused)
        Search_Update(&g_Link);
    return true;
}

static Cheats& Update()
{
    for (int i = 0; i < 2; i++)
    {
        g_Ns += 3000000000;
        Cheats_Update(Pid);
        Search_Update(&g_Link);
    }
    g_Ns += 3000000000;
    return Cheats_Update(Pid);
}

static u32 Search(CheatSearch search, CheatType type, const char* value)
{
    CheatCommand& command = Update().Command;
    command.Search = search;
    command.Type = type;
    Cheats_ParseValue(type, value, &command.Value);
    command.SearchId++;
    Cheats_Send();
    const CheatStatus& status = Update().Status;
    return Cheats_IsSearching() ? ~0u : status.MatchCount;
}

template<typename T> static T& At(size_t offset) { return *(T*)(g_Heap + offset); }

static void TestSearch()
{
    At<u32>(0x100) = At<u32>(0x40000) = At<u32>(HeapSize - 4) = 1234;
    memcpy(g_Heap + 0x202, &At<u32>(0x100), 4); // games keep them aligned
    memcpy(g_ReadOnly, &At<u32>(0x100), 4);
    Check(Search(CheatSearch_New, CheatType_Int, "1234") == 3, "it finds a number everywhere the game can write to");
    At<u32>(0x100) = 1200;
    At<u32>(0x40000) = 1300;
    Check(Search(CheatSearch_Changed, CheatType_Int, "0") == 2, "it keeps what changed");
    At<u32>(0x100) = 1100;
    Check(Search(CheatSearch_Decreased, CheatType_Int, "0") == 1 && Update().Status.Shown[0].Address == (u64)&At<u32>(0x100), "it compares with the last search, not the first");
    Check(Update().Status.Shown[0].Value == 1100, "it shows what's there now");
    Check(Search(CheatSearch_Unchanged, CheatType_Int, "0") == 1 && Search(CheatSearch_Increased, CheatType_Int, "0") == 0, "unchanged and increased");

    memset(g_Heap, 0, sizeof(g_Heap));
    At<s32>(0x10) = -5;
    Check(Search(CheatSearch_New, CheatType_Int, "-5") == 1, "negative numbers");
    At<s32>(0x10) = 3;
    Check(Search(CheatSearch_Increased, CheatType_Int, "0") == 1, "from below zero to above is an increase");
    At<u8>(0x21) = 200;
    Check(Search(CheatSearch_New, CheatType_Byte, "200") == 1 && Search(CheatSearch_Value, CheatType_Byte, "200") == 1, "bytes");
    At<u16>(0x32) = 60000;
    Check(Search(CheatSearch_New, CheatType_Short, "60000") == 1 && Search(CheatSearch_Value, CheatType_Short, "60000") == 1, "2 bytes");
    memset(g_Heap, 0, sizeof(g_Heap));
    At<float>(0x44) = 12.7f;
    At<float>(0x48) = 14.0f;
    Check(Search(CheatSearch_New, CheatType_Float, "12") == 1 && Search(CheatSearch_Value, CheatType_Float, "12.7") == 1, "decimal numbers, also when the game only shows a part");

    Check(Search(CheatSearch_New, CheatType_Byte, "0") > 1000000 && Update().Status.KeptCount > 100000 && Update().Status.KeptCount < 200000, "too many are counted, but not kept");
    At<u8>(0x100) = 1;
    At<u8>(0x18000) = 2;
    Check(Search(CheatSearch_Increased, CheatType_Byte, "0") == 2 && Update().Status.Shown[1].Address == (u64)&At<u8>(0x18000), "the first ones are still right");
}

static void TestStartOver()
{
    memset(g_Heap, 0, sizeof(g_Heap));
    At<u8>(HeapSize - 1) = 1;
    g_Link.Command = { .Sequence = g_Link.Command.Sequence + 2, .SearchId = g_Link.Command.SearchId + 1, .Search = CheatSearch_New, .Type = CheatType_Byte };
    g_StartOverIn = 20;
    Search_Update(&g_Link);
    const u32 count = g_Link.Status.MatchCount;
    Search_Update(&g_Link);
    Check(count < HeapSize - 1 && g_Link.Status.DoneId == g_Link.Command.SearchId && g_Link.Status.MatchCount == 1, "a new search doesn't wait for the last one");
    // the plugin finds the command there when it starts
    Cheats_Update(0);
}

static void TestEdits()
{
    At<u16>(0x50) = At<u16>(0x52) = 7;
    CheatEdit& edit = Update().Command.Edits[2];
    edit = { (u64)&At<u16>(0x50), CheatType_Short, 99, edit.WriteId + 1, false };
    Cheats_Send();
    Check(Update().Status.EditValues[2] == 99 && At<u16>(0x50) == 99 && At<u16>(0x52) == 7, "it writes a number, and nothing next to it");
    At<u16>(0x50) = 50;
    Check(Update().Status.EditValues[2] == 50, "only once");
    edit.Frozen = true;
    Cheats_Send();
    Update();
    At<u16>(0x50) = 50;
    Update();
    Check(At<u16>(0x50) == 99, "or all the time when it's frozen");
    g_LowestValue = ~0u;
    Update();
    Check(g_LowestValue == 99, "it never shows a 0 in between");

    g_HelperPaused = true;
    edit.Value = 70;
    edit.Frozen = false;
    edit.WriteId++;
    Cheats_Send();
    g_Ns += 3000000000;
    Check(Cheats_Update(Pid).Status.EditValues[2] == 99 && Cheats_GetValue(2) == 70, "a new number is shown before the helper wrote it");
    g_HelperPaused = false;
    Update();
    At<u16>(0x50) = 71;
    Update();
    Check(Cheats_GetValue(2) == 71, "and after that, what the game has");
    edit.Frozen = true;
    edit.Address = (u64)g_ReadOnly;
    memset(g_ReadOnly, 1, 4);
    Cheats_Send();
    Update();
    Check(g_ReadOnly[0] == 1, "never where the game can't write");

    edit.Address = (u64)&At<u16>(0x50);
    Cheats_Send();
    Update();
    Cheats_Update(0);
    Check(Update().Command.Edits[2].Frozen, "after a restart of the plugin, it knows what's frozen");
}

static void TestView()
{
    At<u32>(0) = 11;
    At<u32>(0x5C) = 22;
    Cheats& cheats = Update();
    const auto view = [&](u64 address) -> const CheatView&
    {
        cheats.Command.ViewAddress = address;
        Cheats_Send();
        return Update().View;
    };
    const u64 start = (u64)g_Heap - 0x20;
    Check(view(start).Address == start && cheats.View.Readable == 0xFFFFFC && memcmp(&cheats.View.Bytes[0x20], g_Heap, 0x60) == 0, "it shows what's around a number, but not what isn't the game's");
    At<u32>(0x5C) = 23;
    Check(memcmp(&Update().View.Bytes[0x7C], &At<u32>(0x5C), 4) == 0, "and what changes there");
    Check(view((u64)g_ReadOnly).Readable == 0, "nothing where the game can't write");
    view(start);
    view(0);
    At<u32>(0) = 12;
    Update();
    Check(memcmp(&g_Link.View.Bytes[0x20], g_Heap, 4) != 0 && g_Link.View.Address != start, "it stops when nobody looks");
}

static void TestFailures()
{
    CheatEdit& edit = Update().Command.Edits[3];
    edit = { (u64)&At<u32>(0x60), CheatType_Int, 999, edit.WriteId + 1, 0 };
    Cheats_Send();
    g_IsUnreachable = true;
    const bool stays = Cheats_Update(Pid).State == CheatsState_Ready;
    g_IsUnreachable = false;
    Update();
    Check(stays && At<u32>(0x60) == 999, "a read that fails once changes nothing");

    edit.Value = 1000;
    edit.WriteId++;
    Cheats_Send();
    g_IsUnreachable = true;
    for (int i = 0; i < 20; i++)
        Update();
    const bool gone = Cheats_Update(Pid).State == CheatsState_NoHelper;
    g_IsUnreachable = false;
    Check(gone && Update().State == CheatsState_Ready && At<u32>(0x60) == 1000, "after a longer time the helper counts as gone, but a new number isn't lost");
}

static void TestValues()
{
    u32 value;
    char text[16];
    Check(!Cheats_ParseValue(CheatType_Byte, "256", &value) && !Cheats_ParseValue(CheatType_Short, "-1", &value) && !Cheats_ParseValue(CheatType_Int, "2147483648", &value) && !Cheats_ParseValue(CheatType_Int, "", &value) &&
        !Cheats_ParseValue(CheatType_Int, "1-", &value) && !Cheats_ParseValue(CheatType_Float, ".", &value), "wrong numbers are refused");
    Check(Cheats_ParseValue(CheatType_Int, "-2147483648", &value) && value == 0x80000000, "the lowest one");
    Cheats_FormatValue(CheatType_Int, (u32)-12, text, sizeof(text));
    Check(strcmp(text, "-12") == 0, "it shows negative numbers");
}

int main()
{
    Check(Cheats_Update(0).State == CheatsState_NoGame && Cheats_Update(Pid + 1).State == CheatsState_NoAccess && Update().State == CheatsState_NoHelper, "without a game or a helper");
    g_HasHelper = true;
    g_ProgramId = 0x0100000000001000;
    Check(Update().State == CheatsState_NoAccess, "not in switch 1 games");
    g_ProgramId = 0x0400000000001000;
    g_Link = { .Magic = CheatMagic, .Version = CheatVersion + 1 };
    Check(Update().State == CheatsState_OldHelper, "with another version of it");
    g_Link.Version = CheatVersion;
    Check(Update().State == CheatsState_Ready && Update().ProgramId == 0x0400000000001000, "with the right one");
    TestSearch();
    TestStartOver();
    TestEdits();
    TestView();
    TestFailures();
    TestValues();
    return CheckResult();
}
