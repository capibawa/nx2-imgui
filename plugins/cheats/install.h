// puts the helper on the sd card, where kaihen loads it into one game. it also gets the folder of a mod,
// so that the mod plugin can turn it on and off. see ../mods/mods.h for the files in there
#pragma once
#include <switch.h>

struct HelperFile
{
    const void* Data;
    size_t      Size;
    const char* Version;
};

// the one in the plugin
extern const HelperFile CheatHelper;

enum InstallState
{
    Install_None,    // or only another version
    Install_Off,     // in the mod plugin
    Install_Blocked, // another mod is in its place
    Install_Added,   // the game has it when it's started the next time
};

InstallState Install_GetState(u64 program_id, const HelperFile& helper);
// also turns it on again. it works when the game is started the next time
bool Install_Add(u64 program_id, const HelperFile& helper);
// for one that works. if 0.4.0 added it, or the power went out, its folder is missing or doesn't belong to it.
// it would keep mods with the same file from being used, and couldn't be turned off
void Install_MakeMod(u64 program_id, const HelperFile& helper);
// from how many games it was removed, or -1 if it may still be in some
int Install_RemoveAll(const HelperFile& helper);
