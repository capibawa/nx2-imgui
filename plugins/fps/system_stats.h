// load of the gpu, temperatures and battery of the console
#pragma once
#include <switch.h>

static constexpr int UnknownStat = -100;

struct SystemStats
{
    int    GpuLoad;                          // percent, each can be UnknownStat
    int    ChipTemp, BoardTemp, BatteryTemp; // celsius
    int    BatteryCharge;                    // percent
    bool   Charging;
    Result GpuError, TempError, BatteryError; // why they are unknown
};

void System_Start();
// call it for each picture. it only asks for what is wanted while this is called
SystemStats System_Get(bool gpu, bool sensors);
