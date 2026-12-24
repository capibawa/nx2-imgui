// the layeredfs mods of a game. kaihen reads /kaihen/contents/<id>/romfs, exefs and so on when the game
// starts. a mod that is off is in mods/<name>/ next to them, and its files move there and back.
// on.flag in its folder says that it should be on, moved.txt lists its files while they are in place.
// both are written before a file moves, so whatever got cut off can be finished later.
// if mods that are on have the same file, only that of the first one is in place. the others keep theirs
// in their folders. patches for code (<build id>.ips in exefs, exefs_patches or nro_patches) stay there too,
// kaihen reads copies of them that are in /kaihen/exefs_patches and nro_patches while the mod is on. it uses
// all of them, also if two are for the same code.
// next to the mods are order.txt, all-off.txt and <name>.set, with a name in each line
#pragma once
#include "files.h"

struct Patch
{
    std::string Path;    // in the mod's folder
    std::string Target;  // its copy
    u64         Size;
    bool        IsThere; // the copy, it can be of an old version
    bool        IsSame;
};

struct Mod
{
    std::string        Name;
    bool               IsWanted; // on.flag
    bool               IsByHand; // files next to mods/ that belong to no mod. they have no folder yet
    PathHashes         Own;      // files in its folder
    PathHashes         Placed;   // moved.txt. a new version of them can be in Own
    PathHashes         Files;    // both
    std::vector<Patch> Patches;  // not in any of the lists above
    size_t             FileCount;
    u64                Size;     // of all of them

    PathHashes GetPatchHashes() const;
    bool       IsInPlace() const;
};

// mods to have on together, by name
struct ModSet
{
    std::string              Name;
    std::vector<std::string> Mods;

    bool operator==(const ModSet&) const = default;
};

struct GameMods
{
    u64                      Id;
    std::vector<Mod>         Mods;    // the first one wins
    std::vector<std::string> Order;   // order.txt. new mods aren't in it yet
    std::vector<ModSet>      Sets;
    std::vector<std::string> AllOff;  // what was on before all of them were turned off
    std::vector<std::string> Strays;  // copies of patches that no mod has anymore
    PathHashes               KaiMods; // files that the app of that name put there, or wants to delete. it has its own lists
    PathHashes               Cheats;  // the helper of our cheat plugin, if that is from before it was a mod
};

struct GameEntry
{
    u64  Id;
    int  Count, OnCount;
    bool HasByHand; // only known if all mods are off
    bool NeedsMove; // or it can't be ruled out
    bool CanRead;   // if not, only the id is right
};

enum Blocker
{
    Blocker_None,
    Blocker_KaiMods,
    Blocker_Cheats,
};

// what is left to do for a mod, and why some of its files aren't used
struct ModPlan
{
    Blocker    BlockedBy; // has the same files. then none of the mod's move
    PathHashes Entering, Leaving;
    PathHashes Used;      // the files of the mod that the game gets. if it's off, those that it would get
    bool       UsesPatches, PatchesChange;
    size_t     LostCount; // files that a mod above it has too
    int        Winner;    // the index of that mod, or -1 if there are more

    bool NeedsMove() const { return !Entering.empty() || !Leaving.empty() || PatchesChange; }
};

enum ModError
{
    ModError_None,
    ModError_CantMove,
    ModError_CantSave,
    ModError_Incomplete, // some of its files were gone
};

struct ModDetails
{
    std::string Version, Author, Description; // of its mod.ini, the same as for kaimods. can be empty
};

static constexpr u64 ModsGetId(u64 program_id) { return program_id & ~0xFFFul; }
bool IsSameName(const std::string& a, const std::string& b);
bool ComesBefore(const std::string& a, const std::string& b); // in a list
bool HasName(const std::vector<std::string>& names, const std::string& name);
std::string Shorten(const std::string& text, size_t max_length); // in bytes, with ... at the end

// these return false if something can't be read, and log it
// one game that can't be read is still in the list
bool Mods_FindGames(std::vector<GameEntry>* out);
// then kaihen doesn't use any of those in exefs_patches, for no game
bool Mods_HasTooManyPatches();
bool Mods_Read(u64 id, GameMods* out);
bool Mods_ReadDetails(u64 id, const Mod& mod, ModDetails* out);
// one for each mod
std::vector<ModPlan> Mods_GetPlans(const GameMods& game);
// writes what is different, but moves nothing. there is one error for each mod
void Mods_Save(const GameMods& before, GameMods& game, std::vector<ModError>* errors);
// moves the files. never while the game runs, it opens them again for each read. can_go_on is asked before
// each of them. false if it said no, then the rest is left for the next time and that's not an error
bool Mods_Move(GameMods& game, std::vector<ModError>* errors, const std::function<bool()>& can_go_on);
