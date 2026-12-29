// frame rate of the game, from a counter in it: ours, lite salt's, or the one that some versions of kaihen before 1.0.0 have, with
// the cpu load
#pragma once
#include <switch.h>

enum GameStatsState
{
    GameStatsState_Ok,
    GameStatsState_NoAccess, // attach is off, or kaihen doesn't add it to this game
    GameStatsState_NoData,   // nothing in the game counts frames, or only in a way that isn't known here
    GameStatsState_NoFrames, // the game has only just started to draw, or didn't in the last second
};

struct GameStats
{
    GameStatsState State; // the numbers of frames are 0 if it isn't GameStatsState_Ok
    u32            Fps;
    float          FrameMs; // average of the last frames
    u32            CoreMask;  // that the game can use. 0 without access to it
    int            CoreCount; // can be known without frames too, but only some versions of kaihen before 1.0.0 measure it in the game
    u8             CoreLoad[8]; // percent
    u64            FrameCount;  // since the game started
    int            FrameTimeCount;
    float          FrameTimes[10]; // the last ones in ms, the oldest first
    Result         Error;          // for GameStatsState_NoAccess
    Result         CpuError;       // why there's no cpu load in the game
};

GameStats GameStats_Read(u64 pid);
