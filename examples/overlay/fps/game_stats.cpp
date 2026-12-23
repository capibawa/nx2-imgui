#include "game_stats.h"
#include "overlay.h"
#include <kaihen.h>
#include <stddef.h>

// see attach/source/fps.h in kaihen
struct AttachData
{
    u64 CpuMagic;
    u32 CpuVersion;
    u32 CoreMask;
    u32 CpuSequence; // odd while it's written
    u32 CpuError;
    u64 IdleTicks[8], WindowTicks[8], UpdatedAt[8];
    u8  Reserved0[0x28];
    u64 FpsMagic;
    u32 FpsVersion;
    u32 FpsStatus;
    u32 FpsSequence; // odd while it's written
    u32 Reserved1[2];
    u32 Fps;
    u64 FrameCount;
    u64 LastFrameAt;
    u32 FrameTicks[10];
};
static_assert(offsetof(AttachData, FpsMagic) == 0x100 && offsetof(AttachData, FrameTicks) == 0x130);

static constexpr u64 CpuMagic = 0x31444C5550434B48; // HKCPULD1
static constexpr u64 FpsMagic = 0x3130305350464B48; // HKFPS001
static constexpr u64 SearchIntervalNs = 3000000000;

struct Game
{
    Service Memory;
    Handle  Process;

    bool Read(u64 address, void* out, size_t size)
    {
        return R_SUCCEEDED(kaihenReadApplicationMemory(&Memory, Process, address, out, size));
    }
};

// the module isn't in these, and they can have thousands of entries
static u64 SkipRegion(Handle process, u64 address)
{
    static constexpr u32 regions[][2] =
    {
        { InfoType_HeapRegionAddress,  InfoType_HeapRegionSize },
        { InfoType_AliasRegionAddress, InfoType_AliasRegionSize },
        { InfoType_StackRegionAddress, InfoType_StackRegionSize },
    };
    for (const auto& [address_id, size_id] : regions)
    {
        u64 start, size;
        if (R_SUCCEEDED(svcGetInfo(&start, address_id, process, 0)) && R_SUCCEEDED(svcGetInfo(&size, size_id, process, 0)))
            if (address - start < size)
                return start + size;
    }
    return address;
}

static u64 FindAttachData(Game& game)
{
    MemoryInfo region = {};
    for (u64 address = 0;; address = region.addr + region.size)
    {
        const u64 skipped = SkipRegion(game.Process, address);
        if (R_FAILED(kaihenQueryApplicationMemory(&game.Memory, game.Process, skipped, &region)) || region.addr + region.size <= address)
            return 0;
        if (region.type != MemType_CodeMutable || (region.perm & Perm_R) == 0)
            continue;
        // homebrew has it a bit after the start
        u64 words[0x400 / sizeof(u64)];
        if (game.Read(region.addr, words, sizeof(words)))
            for (size_t i = 0; i < sizeof(words) / sizeof(u64); i++)
                if (words[i] == CpuMagic)
                    return region.addr + i * sizeof(u64);
    }
}

static GameStats Decode(const AttachData& data)
{
    GameStats stats = {};
    const u64 now = armGetSystemTick(), second = armGetSystemTickFreq();
    const auto is_recent = [&](u64 tick, u64 max_age) { return tick != 0 && (tick > now || now - tick < max_age); };

    // each core is measured in turn
    for (int i = 0; i < 8 && data.CpuVersion == 1 && data.CpuError == 0; i++)
        if ((data.CoreMask >> i & 1) != 0 && is_recent(data.UpdatedAt[i], 2 * second) && data.WindowTicks[i] != 0 && data.IdleTicks[i] <= data.WindowTicks[i])
            stats.CoreLoad[stats.CoreCount++] = (u8)(100 - data.IdleTicks[i] * 100 / data.WindowTicks[i]);

    if (data.FpsMagic != FpsMagic || data.FpsVersion != 2)
        stats.State = GameStatsState_NoData;
    else if (data.Fps == 0) // until a second has passed
        stats.State = GameStatsState_NoFrames;
    else if (is_recent(data.LastFrameAt, second)) // the old numbers stay there when a game stops drawing
    {
        u64 sum = 0;
        int count = 0;
        for (u32 ticks : data.FrameTicks)
        {
            sum += ticks;
            count += ticks != 0;
        }
        stats.Fps = data.Fps;
        stats.FrameMs = count != 0 ? armTicksToNs(sum) / 1e6f / count : 0.0f;
    }
    return stats;
}

static GameStats ReadStats(Game& game, u64 pid)
{
    static u64 known_pid, address, search_at;
    const u64 now = armTicksToNs(armGetSystemTick());
    if (pid != known_pid)
        address = search_at = 0;
    known_pid = pid;
    if (address == 0 && now >= search_at)
    {
        address = FindAttachData(game);
        search_at = now + SearchIntervalNs;
    }

    AttachData data = {};
    for (int attempt = 0; attempt < 4 && address != 0; attempt++)
    {
        if (!game.Read(address, &data, sizeof(data)) || data.CpuMagic != CpuMagic)
            address = 0;
        else if (((data.CpuSequence | data.FpsSequence) & 1) == 0)
            break;
    }
    return address != 0 ? Decode(data) : GameStats{ .State = GameStatsState_NoData };
}

GameStats GameStats_Read(u64 pid)
{
    static Result last_error;
    GameStats stats = { .State = GameStatsState_NoAccess };
    Game game;
    Result rc = kaihenOpenProcessMemoryService(&game.Memory);
    if (R_SUCCEEDED(rc))
    {
        rc = kaihenGetApplicationProcess(&game.Memory, pid, &game.Process);
        if (R_SUCCEEDED(rc))
        {
            stats = ReadStats(game, pid);
            // never keep it, closing the game while it's open can freeze the console
            svcCloseHandle(game.Process);
        }
        serviceClose(&game.Memory);
    }
    if (R_FAILED(rc) && rc != last_error)
        Overlay_Log("can't read the game: 0x%x", rc);
    last_error = rc;
    return stats;
}
