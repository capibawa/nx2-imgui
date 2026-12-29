// has kaihen add our frame counter to games, which it can since 1.0.0
#pragma once
#include <stddef.h>
#include <switch.h>

struct CounterFile
{
    const u8* Data;
    size_t    Size;
};
extern const CounterFile FrameCounterFile;

enum GameCounterState
{
    GameCounterState_Off,
    GameCounterState_Added,   // to the games that start from now on
    GameCounterState_TooOld,  // kaihen can't add one. some versions from december 2026 have their own
    GameCounterState_Failed,
};

// kaihen takes the counter back when the plugin ends. it can be called again to retry. it only uses the sd card if kaihen isn't
// too old, so also while the console starts
void             GameCounter_Start(const CounterFile& file);
GameCounterState GameCounter_GetState();
Result           GameCounter_GetError(); // from kaihen. 0 if it's only too old
