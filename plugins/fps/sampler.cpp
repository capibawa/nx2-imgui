#include "sampler.h"
#include "clock.h"
#include <algorithm>

// the game keeps the last ten frame times. at 120 fps they are gone after 83 ms
static constexpr u64 MinIntervalMs = 40, MaxIntervalMs = 150; // less than a column of the graph
static constexpr u64 HiddenMs = 700;    // without a call, the hud is off. it asks twice a second
static constexpr u64 ForgetMs = 2000;   // then the old frames are of no use anymore
static constexpr u64 LateMs = 400;      // then the thread doesn't run
static constexpr size_t StackSize = 0x8000;
static constexpr int    Priority = 0x2C;

static Thread g_Thread;
static Mutex  g_Lock;
// all of these need the lock
static Sample g_Sample;
static u64    g_Pid, g_FrameCount, g_CalledAt, g_ReadAt;

static void Read()
{
    GameStats& stats = g_Sample.Stats;
    stats = GameStats_Read(g_Pid);
    g_ReadAt = NowMs();
    // the counter is gone, or another one
    if (stats.State == GameStatsState_NoData || (stats.State == GameStatsState_Ok && stats.FrameCount < g_FrameCount))
    {
        g_Sample.Times.Clear();
        g_FrameCount = 0;
    }
    if (stats.State != GameStatsState_Ok)
        return;
    // before the first one, it's not known which are new
    const u64 added = g_FrameCount != 0 && stats.FrameCount > g_FrameCount ? stats.FrameCount - g_FrameCount : 0;
    const int count = (int)std::min(added, (u64)stats.FrameTimeCount);
    g_FrameCount = stats.FrameCount;
    g_Sample.Times.Add(g_ReadAt, stats.FrameTimes + stats.FrameTimeCount - count, count);
}

static bool IsCalledWithin(u64 ms) { return g_CalledAt != 0 && NowMs() <= g_CalledAt + ms; }

static void RunThread(void*)
{
    while (true)
    {
        u64 wait = MaxIntervalMs;
        mutexLock(&g_Lock);
        // closing the game while it's read can freeze the console, and it's often closed right after home hid the hud
        if (IsCalledWithin(HiddenMs) && g_Pid != 0)
        {
            Read();
            // twice in the time that ten frames take
            if (g_Sample.Stats.FrameMs > 0)
                wait = std::clamp((u64)(g_Sample.Stats.FrameMs * 5), MinIntervalMs, MaxIntervalMs);
        }
        mutexUnlock(&g_Lock);
        svcSleepThread(wait * 1000000);
    }
}

Result Sampler_Start()
{
    mutexInit(&g_Lock);
    Result rc = threadCreate(&g_Thread, RunThread, nullptr, nullptr, StackSize, Priority, -2);
    if (R_FAILED(rc))
        return rc;
    rc = threadStart(&g_Thread);
    if (R_FAILED(rc))
        threadClose(&g_Thread);
    return rc;
}

void Sampler_Get(u64 pid, Sample* out)
{
    mutexLock(&g_Lock);
    if (pid != g_Pid || !IsCalledWithin(ForgetMs))
    {
        g_Sample.Stats = {};
        g_Sample.Times.Clear();
        g_FrameCount = g_ReadAt = 0;
    }
    g_Pid = pid;
    if (g_ReadAt == 0 || NowMs() > g_ReadAt + LateMs)
        Read();
    g_CalledAt = NowMs();
    *out = g_Sample;
    mutexUnlock(&g_Lock);
}
