// reads the counters of a fake game

#include "game_stats.h"
#include "../../check.h"
#include <iterator>
#include <kaihen.h>
#include <map>
#include <math.h>
#include <stddef.h>
#include <string.h>
#include <vector>

static struct
{
    u64  Ns;
    u64  GamePid;
    bool Attached;
    int  OpenHandles; // of the game
    int  Connections, ConnectCount;
    bool Restarted;
    bool ChangesDuringRead;
    std::map<u64, std::vector<u64>> Memory; // of the game
} g_Console;

u64 armGetSystemTick() { return g_Console.Ns += 1000; }
u64 armGetSystemTickFreq() { return 1000000000; }
u64 armTicksToNs(u64 tick) { return tick; }
Result svcCloseHandle(Handle) { g_Console.OpenHandles--; return 0; }
Result svcGetInfo(u64* out, u32 id, Handle, u64)
{
    // the heap is at 0x100000
    *out = id == InfoType_HeapRegionAddress ? 0x100000 : id == InfoType_HeapRegionSize ? 0x100000 : id == InfoType_CoreMask ? 0x30000003F : 0;
    return 0;
}
void serviceClose(Service*) { g_Console.Connections--; }
Result kaihenOpenProcessMemoryService(Service*)
{
    g_Console.Connections++;
    g_Console.ConnectCount++;
    g_Console.Restarted = false;
    return 0;
}
Result kaihenGetApplicationProcess(Service*, u64 pid, Handle* out)
{
    if (g_Console.Restarted || !g_Console.Attached || pid != g_Console.GamePid)
        return 1;
    g_Console.OpenHandles++;
    *out = 1;
    return 0;
}
Result kaihenQueryApplicationMemory(Service*, Handle, u64 address, MemoryInfo* out)
{
    const auto next = g_Console.Memory.upper_bound(address);
    if (next != g_Console.Memory.begin())
    {
        const auto& [start, words] = *std::prev(next);
        if (address < start + words.size() * 8)
        {
            *out = { start, words.size() * 8, start < 0x100000 || start >= 0x200000 ? (u32)MemType_CodeMutable : (u32)MemType_Heap, 0, Perm_R };
            return 0;
        }
    }
    *out = { address, (next == g_Console.Memory.end() ? 0 : next->first) - address, 0, 0, 0 };
    return 0;
}
Result kaihenWriteApplicationMemory(Service*, Handle, u64, const void*, size_t) { return 1; }
Result kaihenReadApplicationMemory(Service*, Handle, u64 address, void* out, size_t size)
{
    MemoryInfo info;
    kaihenQueryApplicationMemory(nullptr, 0, address, &info);
    if (info.type != MemType_CodeMutable || address + size > info.addr + info.size)
        return 1;
    u8* memory = (u8*)g_Console.Memory[info.addr].data() + (address - info.addr);
    memcpy(out, memory, size);
    if (g_Console.ChangesDuringRead && size > 0x20 && size < 0x200)
    {
        // the frame rate is already the new one, but the sequence before it was still the old one
        const u32 half_written = 999;
        const size_t fps = memcmp(out, "HKFPS001", 8) == 0 ? 0 : 0x100;
        memcpy((u8*)out + fps + 0x1C, &half_written, sizeof(half_written));
        *(u32*)(memory + fps + 0x10) += 2;
        g_Console.ChangesDuringRead = false;
    }
    return 0;
}

// what kaihen's attach module keeps in the game, with 60 fps and two cores
static std::vector<u64> AttachData(u32 fps = 60)
{
    std::vector<u64> words(0x1000 / 8);
    u8* data = (u8*)words.data();
    const auto set = [&](size_t offset, auto value) { memcpy(data + offset, &value, sizeof(value)); };
    const u64 now = armGetSystemTick();
    memcpy(data, "HKCPULD1", 8);
    set(0x08, (u32)1);
    set(0x0C, (u32)0b111);
    for (int core = 0; core < 2; core++)
    {
        set(0x18 + core * 8, (u64)(core == 0 ? 25 : 90));
        set(0x58 + core * 8, (u64)100);
        set(0x98 + core * 8, now);
    }
    memcpy(data + 0x100, "HKFPS001", 8);
    set(0x108, (u32)2);
    set(0x11C, fps);
    set(0x120, (u64)1000);
    set(0x128, now);
    for (int i = 0; i < 10; i++)
        set(0x130 + i * 4, (u32)16600000);
    set(0x158, (u32)3);
    return words;
}

// newer versions only have the frame rate
static std::vector<u64> AttachDataWithoutCpu()
{
    std::vector<u64> words = AttachData();
    words.erase(words.begin(), words.begin() + 0x100 / 8);
    words.resize(0x1000 / 8);
    return words;
}

// what lite salt keeps in the game, see source/core/fps.h there. frame i since the start took i + 1 ms
static std::vector<u64> LiteSaltData(int frames, u32 fps)
{
    struct
    {
        u64 Magic;
        u32 Version, Status, Sequence, Modules, Links, Fps;
        u64 Frames, LastTick;
        u32 Ticks[10], NextTick;
        u32 Windows, WindowFps[4], ResolutionOffset;
    } data = { 0x3130305350464B48, 2, 0b100101, (u32)frames * 2, 12, 3, fps, (u64)frames, frames != 0 ? armGetSystemTick() : 0, {}, 0, fps != 0, { fps }, 0x80 };
    static_assert(offsetof(decltype(data), Fps) == 0x1C && offsetof(decltype(data), Ticks) == 0x30 && offsetof(decltype(data), ResolutionOffset) == 0x70);
    // the first one has nothing before it
    for (int i = 1; i < frames; i++, data.NextTick = (data.NextTick + 1) % 10)
        data.Ticks[data.NextTick] = i * 1000000;
    std::vector<u64> words(0x1000 / 8);
    memcpy(words.data(), &data, sizeof(data));
    memcpy(&words[0x80 / 8], "GAMRES01", 8);
    return words;
}

static void TestLiteSalt()
{
    g_Console.GamePid = 304;
    g_Console.Memory.clear();
    g_Console.Memory[0x300000] = LiteSaltData(0, 0);
    Check(GameStats_Read(304).State == GameStatsState_NoFrames, "with lite salt, a game that didn't draw yet isn't shown as 0 fps");
    g_Console.Memory[0x300000] = LiteSaltData(5, 0);
    Check(GameStats_Read(304).State == GameStatsState_NoFrames, "and neither is its first second");
    g_Console.Memory[0x300000] = LiteSaltData(5, 58);
    GameStats stats = GameStats_Read(304);
    Check(stats.State == GameStatsState_Ok && stats.Fps == 58 && stats.FrameCount == 5 && stats.FrameTimeCount == 4 && stats.FrameTimes[0] == 1 && stats.FrameTimes[3] == 4 && stats.FrameMs == 2.5f,
        "it reads the frame rate and the first frame times");
    g_Console.Memory[0x300000] = LiteSaltData(24, 59);
    stats = GameStats_Read(304);
    bool in_order = stats.FrameTimeCount == 10;
    for (int i = 0; i < 10; i++)
        in_order &= stats.FrameTimes[i] == 14 + i;
    Check(stats.Fps == 59 && stats.FrameCount == 24 && in_order && stats.FrameMs == 18.5f, "and the last ten in order once the oldest are replaced");
    Check(stats.CoreCount == 0 && stats.CpuError != 0, "it has no cpu load");
    g_Console.ChangesDuringRead = true;
    Check(GameStats_Read(304).Fps == 59 && !g_Console.ChangesDuringRead, "it reads again if lite salt changed them at the same time");
    g_Console.Ns += 2000000000;
    Check(GameStats_Read(304).State == GameStatsState_NoFrames, "after two seconds without a frame, there are none");
}

int main()
{
    g_Console.Ns = 10000000000;
    g_Console.GamePid = 300;
    GameStats stats = GameStats_Read(300);
    Check(stats.State == GameStatsState_NoAccess && stats.CpuError != 0 && stats.CoreMask == 0, "a game without the attach module is reported, not shown as 0 fps");

    g_Console.Attached = true;
    g_Console.Memory[0x1000] = std::vector<u64>(0x1000 / 8);
    g_Console.Memory[0x100000] = AttachData(); // a copy in the heap isn't the real one
    stats = GameStats_Read(300);
    Check(stats.State == GameStatsState_NoData && stats.CpuError != 0 && stats.CoreMask == 0x3F, "a game without counters is reported, with the cores that it can use");

    g_Console.Memory[0x300000] = AttachData();
    Check(GameStats_Read(300).State == GameStatsState_NoData, "it doesn't search all the time");
    g_Console.Ns += 4000000000;
    g_Console.Memory[0x300000] = AttachData(0);
    Check(GameStats_Read(300).State == GameStatsState_NoFrames, "the first second isn't shown as 0 fps");
    g_Console.Memory[0x300000] = AttachData();
    stats = GameStats_Read(300);
    Check(stats.State == GameStatsState_Ok && stats.Fps == 60 && fabsf(stats.FrameMs - 16.6f) < 0.01f, "it finds the counters and reads the frame rate");
    Check(stats.CoreCount == 2 && stats.CoreLoad[0] == 75 && stats.CoreLoad[1] == 10 && stats.CpuError == 0, "it reads the load of the cores that were measured");
    u32* ticks = (u32*)((u8*)g_Console.Memory[0x300000].data() + 0x130);
    ticks[2] = 50000000;
    ticks[3] = 0;
    stats = GameStats_Read(300);
    Check(stats.FrameCount == 1000 && stats.FrameTimeCount == 9 && stats.FrameTimes[8] == 50.0f && stats.FrameTimes[7] == 16.6f, "the frame times are in order, with the newest last");
    g_Console.ChangesDuringRead = true;
    Check(GameStats_Read(300).Fps == 60 && !g_Console.ChangesDuringRead, "it reads again if the game changed them at the same time");
    Check(g_Console.OpenHandles == 0, "it doesn't hold on to the game");
    const int connects = g_Console.ConnectCount;
    GameStats_Read(300);
    Check(g_Console.Connections == 1 && g_Console.ConnectCount == connects, "but it stays connected to kaihen");
    g_Console.Restarted = true;
    GameStats_Read(300);
    Check(GameStats_Read(300).Fps == 60 && g_Console.Connections == 1, "and connects again after kaihen was restarted");

    g_Console.Ns += 5000000000;
    stats = GameStats_Read(300);
    Check(stats.State == GameStatsState_NoFrames && stats.Fps == 0 && stats.FrameTimeCount == 0 && stats.CoreCount == 0, "a game that stopped has no old numbers, and isn't shown as 0 fps");
    g_Console.Memory[0x300000] = AttachData(0);
    stats = GameStats_Read(300);
    Check(stats.State == GameStatsState_NoFrames && stats.CoreCount == 2 && stats.CoreLoad[0] == 75, "the load of the cores is known without frames too");
    *((u32*)g_Console.Memory[0x300000].data() + 0x108 / 4) = 3;
    stats = GameStats_Read(300);
    Check(stats.State == GameStatsState_NoData && stats.Fps == 0 && stats.CoreCount == 2, "and with a frame counter of another version, which isn't used");

    g_Console.GamePid = 301;
    g_Console.Memory.clear();
    g_Console.Memory[0x500100] = AttachData();
    stats = GameStats_Read(301);
    Check(stats.Fps == 60 && stats.CoreCount == 2, "a new game is searched again");

    g_Console.GamePid = 302;
    g_Console.Memory.clear();
    g_Console.Memory[0x300000] = AttachDataWithoutCpu();
    stats = GameStats_Read(302);
    Check(stats.State == GameStatsState_Ok && stats.Fps == 60 && stats.FrameCount == 1000 && stats.FrameTimeCount == 10, "it finds the frame rate without the cpu load in front of it");
    Check(stats.CoreCount == 0 && stats.CpuError != 0, "and reports that the cpu load is missing");
    g_Console.ChangesDuringRead = true;
    Check(GameStats_Read(302).Fps == 60 && !g_Console.ChangesDuringRead, "it reads that again too if the game changed it at the same time");

    g_Console.GamePid = 303;
    g_Console.Memory[0x2FF000] = std::vector<u64>(0x1000 / 8, 0x0101010101010101);
    stats = GameStats_Read(303);
    Check(stats.Fps == 60 && stats.CoreCount == 0, "what else is in front of it isn't taken for the cpu load");
    TestLiteSalt();
    return CheckResult();
}
