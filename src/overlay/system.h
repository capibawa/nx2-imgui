// what is running on the console
#pragma once
#include <switch.h>

// leaves out alone if it fails
Result System_IsHandheld(bool* out);
// the console's theme. leaves out alone if it fails
Result System_IsLight(bool* out);

struct RunningPrograms
{
    u64 Game; // process ids, 0 if it isn't running
    u64 Home;
};
RunningPrograms System_FindPrograms();

struct SystemFocus
{
    bool Game;     // it's in front, if one is running
    bool Unlocked; // the lock screen is gone. after this program started, only known once something comes to the front
    u32  Sleeps;   // how often the console went to sleep. it can be awake and unlocked again when that's known
};
// a second or two late
SystemFocus System_FindFocus();

// the rest of src/common/input.h, which mods don't need
void Input_Exit();
// once it's safe to use the log
void Input_LogProblems();
