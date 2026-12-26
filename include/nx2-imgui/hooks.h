// replaces functions of the game itself, by their address. kaihen changes the first instruction of each one to a jump.
// only for mods, see examples/mod/function-calls. for functions that the game imports, links.h does it without changing code
#pragma once
#ifndef R_SUCCEEDED // exlaunch has a copy of this in lib.hpp, include that first
#include <switch.h>
#endif

struct Hook
{
    void* Function;    // of the game, from one of the functions below, or from Links_Find
    void* Replacement; // has to take and return the same. the game calls it on any thread
    void* Original;    // calls the game's function. null until it's replaced
};

// the game's own code, which offsets count from. its size is 0 if it wasn't found
MemoryInfo Code_GetMain();
// null if another instruction than the expected one is there, as after most updates of the game. 0 takes any
void* Code_At(u64 offset, u32 expected);
// by its first instructions, as bytes: "FD 7B BE A9 ?? ?? ?? 94". ?? is for any byte, like those of an address, which change
// with updates. null if it's in no place, or in more than one
void* Code_Find(const char* pattern);

// best in main, as the game doesn't use its functions yet. in OnDrawMenu, call it before imgui's functions, see mod.h.
// it replaces none of them if one wasn't found or can't be replaced. not for functions that jump back to their first
// instruction, like very short loops. if kaihen refuses one of them, those with an Original stay replaced. when a function
// here fails, Mod_GetLog() says why
Result Hooks_Install(Hook* hooks, int count);
