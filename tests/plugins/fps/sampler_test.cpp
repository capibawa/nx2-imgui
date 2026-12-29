// runs the thread of the fps plugin with a fake game

#include "sampler.h"
#include "../../check.h"
#include <functional>
#include <math.h>
#include <vector>

struct Stop {};

static u64                      g_Ms;
static ThreadFunc               g_Thread;
static std::vector<float>       g_Frames; // of the game
static double                   g_DrawnMs;
static std::function<float(u64)> g_GetFrameTime; // of the frame that starts then
static int                      g_Reads;
static GameStatsState           g_State;
static u64                      g_EndMs;
static bool                     g_HudShown;
static Sample                   g_Unused;

u64 armGetSystemTick() { return g_Ms * 1000000; }
u64 armTicksToNs(u64 tick) { return tick; }
Result threadCreate(Thread*, ThreadFunc entry, void*, void*, size_t, int, int) { g_Thread = entry; return 0; }
Result threadStart(Thread*) { return 0; }
Result threadClose(Thread*) { return 0; }

static void DrawFrames()
{
    while (true)
    {
        const float ms = g_GetFrameTime((u64)g_DrawnMs);
        if (g_DrawnMs + ms > g_Ms)
            return;
        g_DrawnMs += ms;
        g_Frames.push_back(ms);
    }
}

GameStats GameStats_Read(u64)
{
    g_Reads++;
    DrawFrames();
    if (g_State != GameStatsState_Ok)
        return { .State = g_State };
    GameStats stats = {};
    stats.FrameCount = g_Frames.size();
    const size_t start = g_Frames.size() > 10 ? g_Frames.size() - 10 : 0;
    for (size_t i = start; i < g_Frames.size(); i++)
    {
        stats.FrameTimes[stats.FrameTimeCount++] = g_Frames[i];
        stats.FrameMs += g_Frames[i] / (g_Frames.size() - start);
    }
    return stats;
}

// the hud asks twice a second
void svcSleepThread(s64 ns)
{
    for (const u64 end = g_Ms + ns / 1000000; g_Ms < end;)
        if (++g_Ms % 500 == 0 && g_HudShown)
            Sampler_Get(1, &g_Unused);
    if (g_Ms >= g_EndMs)
        throw Stop();
}

static Sample Get(u64 pid)
{
    static Sample sample;
    Sampler_Get(pid, &sample);
    return sample;
}

static Sample Run(u64 ms, std::function<float(u64)> get_frame_time)
{
    g_GetFrameTime = get_frame_time;
    g_EndMs = g_Ms + ms;
    g_HudShown = true;
    Get(1);
    try { g_Thread(nullptr); }
    catch (const Stop&) {}
    return Get(1);
}

static void Restart()
{
    g_Ms += 10000;
    g_DrawnMs = g_Ms;
    g_Frames.clear();
}

// 60 fps, and one frame that takes longer
static std::function<float(u64)> OneFrame(u64 at, float frame_ms)
{
    return [=, done = false](u64 ms) mutable
    {
        const bool is_it = !done && ms >= at;
        // it's asked again until the frame has ended
        done |= is_it && g_Ms >= ms + frame_ms;
        return is_it ? frame_ms : 1000 / 60.0f;
    };
}

static int CountFrames(const FrameTimes& times)
{
    int count = 0;
    for (const FrameColumn& column : times.Columns)
        count += column.Count;
    return count;
}

static bool IsNear(float a, float b) { return fabsf(a - b) < 0.6f; }

int main()
{
    Sampler_Start();
    for (const float fps : { 30.0f, 60.0f, 120.0f })
    {
        Restart();
        const Sample sample = Run(20000, [=](u64) { return 1000 / fps; });
        const FrameSummary summary = sample.Times.Summarize();
        // the ones before the first read are not known
        Check(CountFrames(sample.Times) >= fps * 19.5f && CountFrames(sample.Times) <= fps * 20 + 1, "no frame is missed or counted twice");
        Check(IsNear(summary.AverageFps, fps) && IsNear(summary.LowFps, fps) && IsNear(summary.MinFps, fps) && IsNear(summary.MaxFps, fps), "a steady game has the same numbers everywhere");
    }

    Restart();
    FrameSummary summary = Run(20000, OneFrame(g_Ms + 10000, 100)).Times.Summarize();
    Check(summary.MinFps > 54 && summary.MinFps < 57 && IsNear(summary.MaxFps, 60) && summary.AverageFps > 59, "a single slow frame makes a second slower");
    // of about 1190 frames, the 11 slowest take 100 + 10 * 16.7 ms
    Check(summary.LowFps > 40.5f && summary.LowFps < 42.5f, "the 1% low is the average of the slowest frames");
    summary = Run(40000, [](u64) { return 1000 / 60.0f; }).Times.Summarize();
    Check(IsNear(summary.LowFps, 60) && IsNear(summary.MinFps, 60), "and it's forgotten when it left the graph");
    // more than there is space for
    summary = Run(40000, [](u64) { return 1000 / 240.0f; }).Times.Summarize();
    Check(summary.LowFps > 200 && summary.LowFps < 245, "very fast games work too");

    Restart();
    const Sample sample = Run(20000, OneFrame(g_Ms + 10000, 4000));
    summary = sample.Times.Summarize();
    Check(IsNear(summary.LowFps, 60) && IsNear(summary.MinFps, 60) && IsNear(summary.AverageFps, 60), "a loading screen doesn't count");
    int empty = 0;
    for (int i = FrameColumnCount - 90; i < FrameColumnCount; i++)
        empty += sample.Times.Get(i).Count == 0;
    Check(empty >= 17 && empty <= 20 && sample.Times.Get(FrameColumnCount - 2).Count > 0, "it's a gap in the graph");

    const auto hide = [](u64 ms)
    {
        g_HudShown = false;
        g_EndMs = g_Ms + ms;
        try { g_Thread(nullptr); }
        catch (const Stop&) {}
    };
    hide(1000);
    const int reads = g_Reads;
    hide(700);
    Check(g_Reads == reads, "it leaves the game alone soon after the hud is hidden");
    Check(CountFrames(Get(1).Times) > 0, "and keeps the graph for a moment");
    hide(5000);
    Check(CountFrames(Get(1).Times) == 0, "and starts from the beginning after that");
    const auto steady = [](u64) { return 1000 / 60.0f; };
    Check(CountFrames(Run(2000, steady).Times) > 0 && CountFrames(Get(2).Times) == 0, "and in another game");

    const auto run_as = [&](GameStatsState state)
    {
        g_State = state;
        const int count = CountFrames(Run(1000, steady).Times);
        g_State = GameStatsState_Ok;
        return count;
    };
    Restart();
    const int before = CountFrames(Run(5000, steady).Times);
    Check(before > 0 && run_as(GameStatsState_NoFrames) == before && run_as(GameStatsState_NoAccess) == before, "the graph stays while the game doesn't draw or can't be read for a moment");
    Check(run_as(GameStatsState_NoData) == 0, "but not without the counter");
    Run(5000, steady);
    g_Frames.clear();
    const int after = CountFrames(Run(1000, steady).Times);
    Check(after > 0 && after <= 61, "or with another one, that starts from the beginning");
    return CheckResult();
}
