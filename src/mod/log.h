// what mods log. all of this works on any thread and never waits, as a hook can run anywhere in the game
#pragma once
#include <switch.h>

// new lines replace the oldest ones
static constexpr u64 MaxLogLines = 2048;

struct LogLine
{
    u64  Ns;        // like NowNs()
    char Text[240]; // without a line break. longer ones end with "..."
};

// copies the line at the position, or the oldest one if that is gone, and moves the position behind it. false if there's
// no other line, or a thread is still writing it. each reader has a position of its own, and starts at 0
bool Log_Read(u64& position, LogLine& out);
// empty if nothing was logged. it's replaced after MaxLogLines more
const char* Log_GetLast();
