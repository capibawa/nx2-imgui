// changes the game's code, which it can't write to itself. kaihen does it
#pragma once
#include <switch.h>

// with the result of connecting to ldr:ro
void Patches_Init(Service ro, Result error);
// the game's own code is wanted again where the last cheat that changed it is off now, or everywhere if others changed it there too.
// call it before those that are on run again
void Patches_Restore(bool (*is_on)(u32 cheat));
void Patches_Write(u64 address, u64 value, u32 size, u32 cheat);
// for code that can't be changed. Patches_Apply returns it, until the next Patches_Restore
void Patches_Fail(Result error);
// gives the game what was written since the last time, or says why it can't. a part of it can wait until the next time
Result Patches_Apply();
