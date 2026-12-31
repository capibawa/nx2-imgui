// some games only get more frames after a few changes to their code. those are in a file for each version of a game, and only
// there while the frame rate that they are for is chosen
#pragma once
#include "nx2-imgui/game.h"
#include "speed_link.h"
#include <string>

enum PatchState : u8
{
    PatchState_Unknown, // it didn't look yet
    PatchState_None,
    PatchState_Ready,   // there is one for some frame rates
    PatchState_Blocked, // the game's code can't be reached or changed. it tries again
    PatchState_Failed,  // it's wrong or doesn't fit, the log says more. the game has its own code then
};

// for each new game
void       Patches_Reset();
// while the game is open. looks for its version once
void       Patches_FindGame(Game& game);
// reads the file for it once, and logs what went wrong. not while the game is open, the sd card can be slow
void       Patches_UseSdCard();
// while the game is open. false if the game couldn't be reached
bool       Patches_Apply(Game& game, FrameRate rate);
PatchState Patches_GetState();
bool       Patches_HasRate(FrameRate rate);
// that a patch for this version of the game has, also if there is none. empty if the version isn't known
const std::string& Patches_GetFileName();
// why it failed, for the menu
const char* Patches_GetFailure();
