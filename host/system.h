// what is running on the console
#pragma once
#include <switch.h>

Result System_IsHandheld(bool* out);

struct RunningPrograms
{
    u64 Game; // process ids, 0 if it isn't running
    u64 Home;
};
RunningPrograms System_FindPrograms();

// a second or two late
bool System_IsGameInFront();
