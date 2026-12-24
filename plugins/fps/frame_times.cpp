#include "frame_times.h"
#include <algorithm>
#include <functional>
#include <string.h>

// longer ones are loading screens, where the game draws nothing
static constexpr float MaxFrameMs = 1000;

// without a copy on the stack, it's too large for that
void FrameTimes::Clear() { memset(this, 0, sizeof(*this)); }

void FrameTimes::Add(u64 now_ms, const float* times, int count)
{
    const u64 newest = now_ms / FrameColumnMs;
    const u64 passed = std::min(newest - Newest, (u64)FrameColumnCount);
    for (u64 i = 0; i < passed; i++)
        Columns[(newest - i) % FrameColumnCount] = {};
    Newest = newest;

    FrameColumn& column = Columns[newest % FrameColumnCount];
    for (int i = 0; i < count; i++)
    {
        if (times[i] >= MaxFrameMs)
        {
            SecondCount = 0;
            SecondMs = 0;
            continue;
        }
        Frames[FrameCount++ % MaxFrameCount] = times[i];
        column.Count++;
        column.SumMs += times[i];
        column.SlowestMs = std::max(column.SlowestMs, times[i]);
        SecondCount++;
        SecondMs += times[i];
        if (SecondMs < 1000)
            continue;
        const float fps = SecondCount * 1000 / SecondMs;
        column.MinFps = column.MinFps == 0 ? fps : std::min(column.MinFps, fps);
        column.MaxFps = std::max(column.MaxFps, fps);
        SecondCount = 0;
        SecondMs = 0;
    }
}

// of the newest frames
static float GetLowFps(const FrameTimes& times, int count)
{
    // a heap with the fastest of them on top
    float slowest[MaxFrameCount / 100];
    const int slowest_count = std::max(count / 100, 1);
    int found = 0;
    for (int i = 1; i <= count; i++)
    {
        const float ms = times.Frames[(times.FrameCount - i) % MaxFrameCount];
        if (found == slowest_count)
        {
            if (ms <= slowest[0])
                continue;
            std::pop_heap(slowest, slowest + found--, std::greater<float>());
        }
        slowest[found++] = ms;
        std::push_heap(slowest, slowest + found, std::greater<float>());
    }
    float sum = 0;
    for (int i = 0; i < found; i++)
        sum += slowest[i];
    return sum > 0 ? found * 1000 / sum : 0;
}

FrameSummary FrameTimes::Summarize() const
{
    FrameSummary summary = {};
    int count = 0;
    float sum = 0;
    for (const FrameColumn& column : Columns)
    {
        count += column.Count;
        sum += column.SumMs;
        if (column.MinFps != 0)
            summary.MinFps = summary.MinFps == 0 ? column.MinFps : std::min(summary.MinFps, column.MinFps);
        summary.MaxFps = std::max(summary.MaxFps, column.MaxFps);
    }
    if (sum > 0)
        summary.AverageFps = count * 1000 / sum;
    summary.LowFps = GetLowFps(*this, std::min(count, MaxFrameCount));
    return summary;
}
