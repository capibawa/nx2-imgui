#include "game_stats.h"
#include "clock.h"
#include "nx2-imgui/game.h"
#include <stddef.h>

// see attach/source/fps.h in kaihen before its pull request 86. some versions don't have the cpu load, and start with FpsMagic.
// so does lite salt, see its source/core/fps.h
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
    u32 FrameTicks[10]; // a ring
    u32 NextFrameTick;  // in it
};
static_assert(offsetof(AttachData, FpsMagic) == 0x100 && offsetof(AttachData, FrameTicks) == 0x130);

static constexpr u64 CpuMagic = 0x31444C5550434B48; // HKCPULD1
static constexpr u64 FpsMagic = 0x3130305350464B48; // HKFPS001
static constexpr u64 SearchIntervalNs = 3000000000;

static GameStats Decode(const AttachData& data)
{
    GameStats stats = {};
    const u64 now = armGetSystemTick(), second = armGetSystemTickFreq();
    const auto is_recent = [&](u64 tick, u64 max_age) { return tick != 0 && (tick > now || now - tick < max_age); };

    stats.CpuError = data.CpuMagic == CpuMagic ? data.CpuError : MAKERESULT(Module_Libnx, LibnxError_NotFound);
    // each core is measured in turn
    for (int i = 0; i < 8 && data.CpuVersion == 1 && data.CpuError == 0; i++)
        if ((data.CoreMask >> i & 1) != 0 && is_recent(data.UpdatedAt[i], 2 * second) && data.WindowTicks[i] != 0 && data.IdleTicks[i] <= data.WindowTicks[i])
            stats.CoreLoad[stats.CoreCount++] = (u8)(100 - data.IdleTicks[i] * 100 / data.WindowTicks[i]);

    if (data.FpsVersion != 2)
        stats.State = GameStatsState_NoData;
    // it's 0 until a second has passed, and the old numbers stay there when a game stops drawing
    else if (data.Fps == 0 || !is_recent(data.LastFrameAt, second))
        stats.State = GameStatsState_NoFrames;
    else
    {
        u64 sum = 0;
        int count = 0;
        for (int i = 0; i < 10; i++)
        {
            const u32 ticks = data.FrameTicks[(data.NextFrameTick % 10 + i) % 10];
            if (ticks == 0)
                continue;
            sum += ticks;
            stats.FrameTimes[count++] = armTicksToNs(ticks) / 1e6f;
        }
        stats.FrameTimeCount = count;
        stats.FrameCount = data.FrameCount;
        stats.Fps = data.Fps;
        stats.FrameMs = count != 0 ? armTicksToNs(sum) / 1e6f / count : 0.0f;
    }
    return stats;
}

static GameStats ReadStats(Game& game, u64 pid)
{
    static u64 known_pid, address, search_at;
    static size_t skipped; // what's missing at the start of AttachData
    const u64 now = NowNs();
    if (pid != known_pid)
        address = search_at = 0;
    known_pid = pid;
    if (address == 0 && now >= search_at)
    {
        address = game.Find(FpsMagic);
        skipped = offsetof(AttachData, FpsMagic);
        u64 magic;
        if (address != 0 && game.Read(address - skipped, &magic, sizeof(magic)) && magic == CpuMagic)
        {
            address -= skipped;
            skipped = 0;
        }
        search_at = now + SearchIntervalNs;
    }

    AttachData data = {}, after = {};
    const auto read = [&](AttachData* out) { return game.Read(address, (u8*)out + skipped, sizeof(*out) - skipped); };
    for (int attempt = 0; attempt < 4 && address != 0; attempt++)
    {
        if (!read(&data) || data.FpsMagic != FpsMagic || !read(&after))
            address = 0;
        // or it changed while it was read
        else if (((data.CpuSequence | data.FpsSequence) & 1) == 0 && data.CpuSequence == after.CpuSequence && data.FpsSequence == after.FpsSequence)
            break;
    }
    return address != 0 ? Decode(data) : GameStats{ .State = GameStatsState_NoData };
}

GameStats GameStats_Read(u64 pid)
{
    GameStats stats = { .State = GameStatsState_NoAccess };
    static Game game; // stays connected, this runs many times a second
    stats.Error = game.Open(pid);
    if (R_SUCCEEDED(stats.Error))
    {
        stats = ReadStats(game, pid);
        game.Close();
    }
    return stats;
}
