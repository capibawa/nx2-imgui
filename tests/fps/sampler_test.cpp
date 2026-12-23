// runs the thread of the fps plugin with a fake game

#include "sampler.h"
#include "../check.h"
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
static u64                      g_EndMs;
static bool                     g_HudShown;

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
            Sampler_Get(1);
    if (g_Ms >= g_EndMs)
        throw Stop();
}

static Sample Run(u64 ms, std::function<float(u64)> get_frame_time)
{
    g_GetFrameTime = get_frame_time;
    g_EndMs = g_Ms + ms;
    g_HudShown = true;
    Sampler_Get(1);
    try { g_Thread(nullptr); }
    catch (const Stop&) {}
    return Sampler_Get(1);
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
        Check(IsNear(summary.AverageFps, fps) && IsNear(summary.LowFps, fps) && IsNear(summary.SlowestMs, 1000 / fps), "a steady game has the same numbers everywhere");
    }

    Restart();
    FrameSummary summary = Run(20000, OneFrame(g_Ms + 10000, 100)).Times.Summarize();
    Check(IsNear(summary.SlowestMs, 100) && summary.LowFps > 54 && summary.LowFps < 57 && summary.AverageFps > 59, "a single slow frame is found");
    summary = Run(35000, [](u64) { return 1000 / 60.0f; }).Times.Summarize();
    Check(IsNear(summary.SlowestMs, 16.7f) && IsNear(summary.LowFps, 60), "and forgotten after 30 seconds");

    Restart();
    const Sample sample = Run(20000, OneFrame(g_Ms + 10000, 4000));
    summary = sample.Times.Summarize();
    Check(IsNear(summary.SlowestMs, 16.7f) && IsNear(summary.LowFps, 60) && IsNear(summary.AverageFps, 60), "a loading screen doesn't count");
    int empty = 0;
    for (int i = FrameColumnCount - 60; i < FrameColumnCount; i++)
        empty += sample.Times.Get(i).Count == 0;
    Check(empty >= 11 && empty <= 14 && sample.Times.Get(FrameColumnCount - 2).Count > 0, "it's a gap in the graph");

    g_HudShown = false;
    g_EndMs = g_Ms + 5000;
    try { g_Thread(nullptr); }
    catch (const Stop&) {}
    const int reads = g_Reads;
    g_EndMs = g_Ms + 5000;
    try { g_Thread(nullptr); }
    catch (const Stop&) {}
    Check(g_Reads == reads, "it leaves the game alone while the hud is off");
    Check(CountFrames(Sampler_Get(1).Times) == 0, "and starts from the beginning after that");
    Check(CountFrames(Run(2000, [](u64) { return 1000 / 60.0f; }).Times) > 0 && CountFrames(Sampler_Get(2).Times) == 0, "and in another game");
    return CheckResult();
}
