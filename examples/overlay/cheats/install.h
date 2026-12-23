// puts the helper on the sd card, where kaihen loads it into one game
#pragma once
#include <switch.h>

struct HelperFile
{
    const void* Data;
    size_t      Size;
};

// the one in the plugin
extern const HelperFile CheatHelper;

// only this version of it
bool Install_IsInstalled(u64 program_id, const HelperFile& helper);
// it works when the game is started the next time
bool Install_Add(u64 program_id, const HelperFile& helper);
// from how many games it was removed, or -1 if it may still be in some
int Install_RemoveAll(const HelperFile& helper);
