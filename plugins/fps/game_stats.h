// frame rate and cpu load of the game, from kaihen's attach module
#pragma once
#include <switch.h>

enum GameStatsState
{
    GameStatsState_Ok,
    GameStatsState_NoAccess, // attach is off, or this isn't a switch 2 game
    GameStatsState_NoData,   // kaihen is too old to count frames
    GameStatsState_NoFrames, // the game has only just started to draw, or not yet
};

struct GameStats
{
    GameStatsState State;
    u32            Fps;
    float          FrameMs; // average of the last frames
    int            CoreCount;
    u8             CoreLoad[8]; // percent
    u64            FrameCount;  // since the game started
    int            FrameTimeCount;
    float          FrameTimes[10]; // the last ones in ms, the oldest first
    Result         Error;          // for GameStatsState_NoAccess
    Result         CpuError;       // why there's no cpu load
};

GameStats GameStats_Read(u64 pid);
