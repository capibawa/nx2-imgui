// modules call the functions of others through links, which the game's loader fills in, many of them only at the first call.
// this makes them point somewhere else, so no code has to change
#pragma once
#include <switch.h>

struct Link
{
    const char* Name;
    void*       Replacement;
    void*       Original; // where it pointed to. null if no module has one that can be changed
};

// a function of any module, or null
void* Links_Find(const char* name);
// in all modules. own_functions is for links to a function that is in the same module
void Links_Replace(Link* links, int count, bool own_functions);
