// what hen can do with plugins, see kaihen/protocol.h
#pragma once
#include <kaihen.h>

enum : u32
{
    HenCommand_AddGameModules  = 28,  // HenModuleFolder, for games that start while the session is open
    HenCommand_RunAction       = 100, // HenAction, says only that it was accepted
    HenCommand_GetActionStatus = 101, // returns HenActionStatus of the last one
    HenCommand_GetProcess      = 103, // HenPluginName, returns HenProcess
};

struct HenModuleFolder { char Path[64]; };

enum HenActionType : u32
{
    HenActionType_Start = 1,
    HenActionType_Stop, // asks it to close, and waits up to 5 seconds
    HenActionType_Restart,
    HenActionType_ForceStop,
};

struct HenAction
{
    HenPluginName Name;
    HenActionType Type;
    u32           Reserved;
};

static constexpr u32 HenActionPhase_Finished = 3;

struct HenActionStatus
{
    u32    Phase, Stage;
    Result Error;
    u32    Outcome;
    u64    ProcessId;
};

enum HenState : u32
{
    HenState_Stopped,
    HenState_Running,
    HenState_Unknown, // which process it is
    HenState_Closing, // was asked to, but didn't yet
};

struct HenProcess
{
    u64      Id;
    HenState State;
    u32      Reserved;
};

static constexpr Result HenResult_NoFile = 0x202; // from fs
static constexpr Result HenResult_BadFile = 0x55c;
static constexpr Result HenResult_Exited = 0x75c;
static constexpr Result HenResult_Busy = 0x95c;
static constexpr Result HenResult_UnknownProcess = 0xb5c;
static constexpr Result HenResult_StillRunning = 0xd5c;
static constexpr Result HenResult_UnknownCommand = 0x1ba0a;
