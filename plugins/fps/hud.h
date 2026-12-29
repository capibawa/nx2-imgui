// draws the numbers on top of the game
#pragma once
#include "sampler.h"
#include "settings.h"
#include "system_stats.h"

struct HudData
{
    Sample       Game;
    FrameSummary Summary; // of the game's frame times
    SystemStats  System;
};

struct HudRect
{
    int X, Y, Width, Height; // in pixels of the screen
};

// what is unknown is left out, and nothing is drawn without the rest. returns where it is
HudRect Hud_Draw(const Settings& settings, const HudData& data);
