// reads the game often enough to see each frame, also while nothing is drawn
#pragma once
#include "frame_times.h"
#include "game_stats.h"

struct Sample
{
    GameStats  Stats;
    FrameTimes Times;
};

// without the thread it still works, but misses frames
Result Sampler_Start();
// call it for each picture. the thread only reads the game while this is called
void   Sampler_Get(u64 pid, Sample* out);
