// reads and changes the mods in a thread. changes for the running game wait until it's closed, without the menu too
#pragma once
#include "mods.h"
#include "patches.h"
#include <optional>

static constexpr u64 UnknownGame = ~0ul; // something runs

// what kaihen did when a game was started
struct LastStart
{
    u64    Id;     // 0 if there was none
    Result Error;  // then the game started without its romfs mods
    u32    Files;  // in romfs, for exefs it doesn't say
    bool   IsUsed; // these, or a romfs.bin
};

struct Rival
{
    size_t Index, Common, Winner, Used;
};

struct Manager
{
    bool                     IsRead, CanRead;
    bool                     IsOff;    // kaihen doesn't load any mods
    bool                     HasTooManyPatches;
    LastStart                Started;
    u64                      Running;  // the id of the game, 0 or UnknownGame
    u64                      Shown;    // the game whose mods are below, or 0 for the list of games
    GameMods                 Game;
    std::string              GameName;
    std::vector<ModError>    Errors;   // of Game.Mods, since the menu was opened
    std::vector<ModPlan>     Plans;
    std::vector<PatchUse>    PatchUses; // of Game.Mods, in the running game
    std::vector<GameEntry>   Games;
    std::vector<std::string> GameNames;
    std::string              DetailsOf; // a mod, or empty
    bool                     HasDetails;
    ModDetails               Details;

    // found once after each read of the sd card. optional, because they can be empty too
    mutable std::optional<std::vector<size_t>> Rows;
    mutable std::optional<std::vector<Rival>>  Rivals;
};

// what is shown now stays until the next was read, or it would flash. not if that takes longer than this
static constexpr u64 MaxWaitMs = 300;

Result   Manager_Start();
// call it when the menu is opened. it starts with the running game again
void     Manager_Open();
// call it for each picture. nothing changes it until Manager_Unlock()
Manager& Manager_Lock();
void     Manager_Unlock();
// these need the lock
void     Manager_Show(u64 id);
void     Manager_ShowDetails(const std::string& mod); // or empty
bool     Manager_CanShowDetails();
void     Manager_SetWanted(const std::string& mod, bool wanted);
void     Manager_Swap(size_t mod, size_t other); // whose files are used
void     Manager_TurnAllOff();
void     Manager_TurnBackOn(); // what was on before that
void     Manager_AddSet();     // of what is on, named after it
void     Manager_UseSet(const ModSet& set);
void     Manager_RemoveSet(const std::string& set);
bool     Manager_IsSetOn(const ModSet& set);
