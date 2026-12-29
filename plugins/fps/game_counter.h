// has kaihen add our frame counter to games. versions from before its pull request 86 count the frames themselves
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
    GameCounterState_BuiltIn, // kaihen can't add one, it's an older version
    GameCounterState_Failed,
};

// uses the sd card. kaihen takes the counter back when the plugin ends
void             GameCounter_Start(const CounterFile& file);
GameCounterState GameCounter_GetState();
