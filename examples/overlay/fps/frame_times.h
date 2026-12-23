// the frame times of the last 36 seconds
#pragma once
#include <switch.h>

static constexpr int FrameColumnCount = 180;
static constexpr u64 FrameColumnMs = 200;
static constexpr int MaxFrameCount = 4320; // at 120 fps

struct FrameColumn
{
    int   Count; // 0 if nothing was drawn
    float SumMs, SlowestMs;
    float MinFps, MaxFps; // of the seconds that ended in it, 0 for none
};

struct FrameSummary
{
    float LowFps; // of the slowest 1% of the frames
    float MinFps, MaxFps, AverageFps; // of whole seconds. all are 0 if there are none yet
};

struct FrameTimes
{
    FrameColumn Columns[FrameColumnCount]; // a ring
    u64         Newest;                    // counts all columns since the start
    float       Frames[MaxFrameCount];     // a ring too
    u64         FrameCount;                // since the start
    int         SecondCount;               // the frames of the second that didn't end yet
    float       SecondMs;

    void Clear();
    // times are in ms, the oldest first
    void Add(u64 now_ms, const float* times, int count);
    // 0 is the oldest
    const FrameColumn& Get(int index) const { return Columns[(Newest + 1 + index) % FrameColumnCount]; }
    FrameSummary Summarize() const;
};
