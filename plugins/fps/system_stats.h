// load of the cpu and gpu, temperatures and battery of the console
#pragma once
#include <switch.h>

static constexpr int UnknownStat = -100;

struct SystemStats
{
    int    GpuLoad;                          // percent, each of these can be UnknownStat
    int    ChipTemp, BoardTemp, BatteryTemp; // celsius
    int    BatteryCharge;                    // percent
    bool   Charging;
    int    CoreCount;                        // of those that are known
    u8     CoreLoad[8];                      // percent
    Result CpuError, GpuError, TempError, BatteryError; // why they are unknown
};

void System_Start();
// call it for each picture. it only asks for what is wanted while this is called. cores is a mask of those to measure, which
// needs kaihen 1.0.0. older versions keep plugins on one core that games don't use
SystemStats System_Get(u32 cores, bool gpu, bool sensors);
