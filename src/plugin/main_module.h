// the game's own code, and the file names for its version
#pragma once
#include "nx2-imgui/game.h"
#include <stdio.h>
#include <string>

struct MainModule
{
    u64         Start = 0, End = 0;
    std::string Id; // the first 16 digits of the build id, as in file names. empty if it wasn't found
};

inline MainModule FindMainModule(Game& game)
{
    const std::vector<GameModule> modules = game.FindModules();
    // the first one is the game's loader
    if (modules.size() < 2)
        return {};
    std::vector<u8> id = game.ReadBuildId(modules[1]);
    if (id.empty())
        return {};
    id.resize(8);
    MainModule main = { modules[1].Start, modules[1].End, {} };
    for (const u8 value : id)
    {
        char digits[3];
        snprintf(digits, sizeof(digits), "%02X", value);
        main.Id += digits;
    }
    return main;
}
