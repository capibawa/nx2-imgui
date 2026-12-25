// talks to the helper in the game
#pragma once
#include "cheat_link.h"

enum CheatsState
{
    CheatsState_NoGame,
    CheatsState_NoAccess, // attach is off, or this isn't a switch 2 game
    CheatsState_NoHelper,
    CheatsState_OldHelper,
    CheatsState_Ready,
};

struct Cheats
{
    CheatsState  State;
    u64          ProgramId;
    CheatStatus  Status;
    CheatView    View;
    CheatCommand Command; // call Cheats_Send() after a change
};

// call it for each frame. it only asks the helper now and then
Cheats& Cheats_Update(u64 pid);
void    Cheats_Send();
bool    Cheats_IsSearching();
// of an edit, also when the helper didn't write it yet
u32     Cheats_GetValue(int edit);

// "-12", "3.5". false if it's not a number, or not possible for the type. 1 and 2 bytes can't be negative
bool Cheats_ParseValue(CheatType type, const char* text, u32* out);
void Cheats_FormatValue(CheatType type, u32 value, char* out, size_t size, int digits = 7); // of a decimal number
