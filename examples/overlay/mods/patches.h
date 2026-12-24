// looks into the running game to see if kaihen used the code patches of a mod. it doesn't say if it didn't
#pragma once
#include <string>
#include <switch.h>
#include <vector>

enum PatchUse
{
    PatchUse_None,         // there's nothing to check
    PatchUse_Unknown,
    PatchUse_Used,
    PatchUse_Replaced,     // the patch of another mod is there instead
    PatchUse_NotUsed,      // it's for this code, but isn't in it
    PatchUse_OtherVersion, // of the game
};

// one for each list of .ips files. files for several versions can be in the same one
std::vector<PatchUse> Patches_Check(u64 pid, const std::vector<std::vector<std::string>>& mods);
