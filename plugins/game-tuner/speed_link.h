// what the plugin and its module in the game share. it's at the start of the module's data
#pragma once
#include <switch.h>

static constexpr u64 SpeedMagic = 0x314445455053584E; // NXSPEED1
static constexpr u32 SpeedVersion = 4;
static constexpr u32 SpeedNormal = 100;

// at the normal speed
enum FrameRate : u32
{
    FrameRate_Own, // what the game wants
    FrameRate_30,
    FrameRate_40,
    FrameRate_60,
    FrameRate_120,
};

// with 60 hz, every other frame would be there for twice as long at 40 fps
constexpr bool Needs120Hz(FrameRate rate) { return rate == FrameRate_40 || rate == FrameRate_120; }

// for 120 hz, the console can change the resolution of a tv. games don't expect that, and then only a part of their picture is
// visible. so they stay at 60 hz there, and so do games that don't use nvn
constexpr FrameRate LimitFrameRate(FrameRate rate, bool has_60_hz)
{
    if (!has_60_hz || !Needs120Hz(rate))
        return rate;
    return rate == FrameRate_120 ? FrameRate_60 : FrameRate_Own;
}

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
    u32 FrameCount;        // 0 if it can't see the game's frames, or not yet. nothing works without them
    u32 HasOtherCounter;   // like lite salt. the module does nothing then
    u32 IsOnTv;            // for the game. older games can also be told that in handheld, by a setting of the console
    u32 IsWithoutNvn;      // it only sees the sdk show the pictures. more than 60 fps isn't proven to work then
    u32 NeedsOverlay120Hz; // the sdk of older games can't ask for it
};

struct SpeedLink
{
    u64          Magic;
    u32          Version;
    u32          Reserved;
    SpeedCommand Command;
    SpeedStatus  Status;
};
