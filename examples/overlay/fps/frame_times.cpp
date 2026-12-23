#include "frame_times.h"
#include <algorithm>

// longer ones are loading screens, where the game draws nothing
static constexpr float MaxFrameMs = 1000;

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
        column.Count++;
        column.SumMs += times[i];
        column.SlowestMs = std::max(column.SlowestMs, times[i]);
        SecondCount++;
        SecondMs += times[i];
        if (SecondMs < 1000)
            continue;
        const float fps = SecondCount * 1000 / SecondMs;
        column.LowFps = column.LowFps == 0 ? fps : std::min(column.LowFps, fps);
        SecondCount = 0;
        SecondMs = 0;
    }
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
        summary.SlowestMs = std::max(summary.SlowestMs, column.SlowestMs);
        if (column.LowFps != 0)
            summary.LowFps = summary.LowFps == 0 ? column.LowFps : std::min(summary.LowFps, column.LowFps);
    }
    if (sum > 0)
        summary.AverageFps = count * 1000 / sum;
    return summary;
}
