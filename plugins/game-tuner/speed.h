// talks to the module in the game
#pragma once
#include "patches.h"
#include "speed_link.h"

enum SpeedState
{
    SpeedState_NoGame,
    SpeedState_NoAccess, // attach is off, or it's a 32-bit game
    SpeedState_NoModule, // it's off, or the game has to be started again
    SpeedState_OldModule,
    SpeedState_Ready,
};

struct Speed
{
    SpeedState   State;
    u64          ProgramId; // 0 until the game could be reached
    bool         IsOn;      // from the next start of the game
    SpeedStatus  Status;
    u32          FrameRate; // the chosen one. call Speed_Send() after a change of this or the command
    SpeedCommand Command = { .Percent = SpeedNormal }; // its frame rate is the one that the game can have, don't change that
    PatchState   Patch;     // for the frame rate
    bool         HasNoFrames; // it had enough time for the first one

    bool CanChange() const { return State == SpeedState_Ready && IsOn && !Status.HasOtherCounter && Status.FrameCount != 0; }
};

// call it for each frame. it only asks the game now and then
Speed& Speed_Update(u64 pid);
void   Speed_Send();
// false if it failed, the log says why. turning it off also brings back the normal speed and frame rate right away
bool   Speed_SetOn(bool is_on);
// brings back the normal speed and frame rate. a game that is paused couldn't go on without the plugin
void   Speed_Stop();
