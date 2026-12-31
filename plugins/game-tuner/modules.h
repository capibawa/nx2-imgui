// has kaihen add our module to the games that the user wants. each of them has a folder with a copy of it
#pragma once
#include <stddef.h>
#include <switch.h>

struct ModuleFile
{
    const u8* Data;
    size_t    Size;
};
extern const ModuleFile SpeedModule;

// kaihen takes the modules back when the plugin ends. it can be called again to retry. it only uses the sd card if kaihen isn't
// too old, so also while the console starts
void   Modules_Start(const ModuleFile& file);
// why kaihen doesn't add them, HenResult_UnknownCommand if it's too old
Result Modules_GetError();
// the name of this plugin in 0.12.0. both would add a module to the game, and find each other's
bool   Modules_HasGameSpeed();

bool Modules_IsOn(u64 program_id);
// works when the game is started the next time. false if it failed, the log says why
bool Modules_SetOn(u64 program_id, bool is_on, const ModuleFile& file);
