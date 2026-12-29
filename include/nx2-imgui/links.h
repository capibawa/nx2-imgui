// modules call the functions of others through links, which the game's loader fills in, many of them only at the first call.
// this makes them point somewhere else, so no code has to change. only for mods, see examples/mod/log
#pragma once
#ifndef R_SUCCEEDED // exlaunch has a copy of this in lib.hpp, include that first
#include <switch.h>
#endif

struct Link
{
    const char* Name;        // of the function, as the compiler writes it
    void*       Replacement; // the game calls it on any thread
    void*       Original;    // where it pointed to. null if no module has one that can be changed
};

// a function of any module, or null
void* Links_Find(const char* name);
// the full name of a function that the modules have links to, from a part of it. null if there is none
const char* Links_FindName(const char* part);
// in all modules. own_functions is for links to a function that is in the same module
void Links_Replace(Link* links, int count, bool own_functions);
