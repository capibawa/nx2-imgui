// what the plugin and the helper in the game share. it's at the start of the helper's data
#pragma once
#include <switch.h>

static constexpr u64 CheatMagic = 0x315441454843584E; // NXCHEAT1
static constexpr u32 CheatVersion = 11;
static constexpr int CheatShownCount = 50, CheatEditCount = 8, CheatViewSize = 384, CheatViewPart = 16;

enum CheatType : u32
{
    CheatType_Byte,
    CheatType_Short,
    CheatType_Int,
    CheatType_Float,
    CheatType_COUNT,
};

static constexpr u32 GetTypeSize(CheatType type) { return type == CheatType_Byte ? 1 : type == CheatType_Short ? 2 : 4; }

enum CheatSearch : u32
{
    CheatSearch_New,
    CheatSearch_Value, // the others only look at earlier matches
    CheatSearch_Changed,
    CheatSearch_Unchanged,
    CheatSearch_Increased,
    CheatSearch_Decreased,
};

struct CheatEdit
{
    u64       Address; // 0 for none
    CheatType Type;
    u32       Value;
    u32       WriteId; // write it once when this changes
    u32       Frozen;  // write it all the time
};

// from the plugin
struct CheatCommand
{
    u32         Sequence; // odd while it's written
    u32         SearchId; // search when this changes
    CheatSearch Search;
    CheatType   Type;
    u32         Value;
    u32         Reserved;
    CheatEdit   Edits[CheatEditCount];
    u64         ViewAddress; // show what's there. a multiple of CheatViewPart, or 0 for nothing
};

struct CheatMatch
{
    u64 Address;
    u32 Value;
    u32 Reserved;
};

// from the helper
struct CheatStatus
{
    u32        DoneId; // the last SearchId that is done
    u32        SearchedMb;
    u32        MatchCount, KeptCount; // it can't remember too many
    Result     Error;                 // why it isn't running
    Result     CodesError;            // why it can't change the game's code
    u32        StoppedId;             // of the last cheat with an endless loop, 0 if there is none
    u32        Reserved;
    CheatMatch Shown[CheatShownCount];
    u32        EditWriteIds[CheatEditCount]; // the last WriteId that is done. the plugin has to read it before the value
    u32        EditValues[CheatEditCount];   // what's there now
};

// from the helper
struct CheatView
{
    u64 Address;  // the ViewAddress that this is for. the plugin has to read it before the rest
    u32 Readable; // a bit for each CheatViewPart
    u32 Reserved;
    u8  Bytes[CheatViewSize];
};

static constexpr int CheatWordCount = 0x2000; // for all cheats that are on

// from the plugin, codes in the format of atmosphère
struct CheatCodes
{
    u32 Sequence; // odd while it's written
    u32 WordCount;
    u64 MainAddress; // of the game's own code
    u32 Words[CheatWordCount]; // before those of each cheat, its id and how many they are
};

struct CheatLink
{
    u64          Magic;
    u32          Version;
    u32          Reserved;
    CheatStatus  Status;
    CheatCommand Command;
    CheatCodes   Codes;
    CheatView    View;
};
