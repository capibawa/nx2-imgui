// the frame times of the last 30 seconds
#pragma once
#include <switch.h>

static constexpr int FrameColumnCount = 100;
static constexpr u64 FrameColumnMs = 300;

struct FrameColumn
{
    int   Count; // 0 if nothing was drawn
    float SumMs, SlowestMs;
    float LowFps; // of the seconds that ended in it, 0 for none
};

struct FrameSummary
{
    float LowFps, AverageFps, SlowestMs; // 0 if there are none yet
};

struct FrameTimes
{
    FrameColumn Columns[FrameColumnCount]; // a ring
    u64         Newest;                    // counts all columns since the start
    int         SecondCount;               // the frames of the second that didn't end yet
    float       SecondMs;

    // times are in ms, the oldest first
    void Add(u64 now_ms, const float* times, int count);
    // 0 is the oldest
    const FrameColumn& Get(int index) const { return Columns[(Newest + 1 + index) % FrameColumnCount]; }
    FrameSummary Summarize() const;
};
