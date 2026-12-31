// what the plugin and its module in the game share. it's at the start of the module's data
#pragma once
#include <switch.h>

static constexpr u64 SpeedMagic = 0x314445455053584E; // NXSPEED1
static constexpr u32 SpeedVersion = 2;
static constexpr u32 SpeedNormal = 100;

// at the normal speed
enum FrameRate : u32
{
    FrameRate_Own, // what the game wants
    FrameRate_30,
    FrameRate_60,
    FrameRate_120,
    FrameRate_Uncapped,
};

// from the plugin. each of them works without the others, so it doesn't matter if the game sees one of them a frame later
struct SpeedCommand
{
    u32 Percent;
    u32 IsPaused;
    u32 KeepsFrameRate; // only changes the clocks
    u32 StepId;         // while it's paused, the game makes one more frame when this changes
    u32 FrameRate;

    bool operator==(const SpeedCommand&) const = default;
};

// from the module
struct SpeedStatus
{
    u32 FrameCount;      // 0 if it can't see the game's frames, or not yet. nothing works without them
    u32 HasClock;        // the game has asked for the time
    u32 HasOtherCounter; // like lite salt. the module does nothing then
    u32 CanAskScreen;    // for 120 hz and vrr. the sdk of older games can't, then the overlay has to
};

struct SpeedLink
{
    u64          Magic;
    u32          Version;
    u32          Reserved;
    SpeedCommand Command;
    SpeedStatus  Status;
};
