// what a counter in the game keeps for others to read. ours in counter/, lite salt, and some versions of kaihen before 1.0.0 all
// use this
#pragma once
#include <stddef.h>
#include <switch.h>

static constexpr u64 FpsMagic = 0x3130305350464B48; // HKFPS001
static constexpr u32 FpsVersion = 2;

static constexpr u32 FpsStatus_Counting = 1 << 2; // others say more about how they count

struct FrameCounter
{
    u64 Magic;
    u32 Version;
    u32 Status;
    u32 Sequence; // odd while it's written
    u32 Reserved0[2];
    u32 Fps; // in the last whole second
    u64 FrameCount;
    u64 LastFrameAt;
    u32 FrameTicks[10]; // a ring
    u32 NextFrameTick;  // in it
    u32 WindowCount;
    u32 WindowFps[4];
    u32 ResolutionOffset; // 0 without
    u32 Reserved1;
};
static_assert(offsetof(FrameCounter, Fps) == 0x1C && offsetof(FrameCounter, FrameTicks) == 0x30 && offsetof(FrameCounter, ResolutionOffset) == 0x70 && sizeof(FrameCounter) == 0x78);
