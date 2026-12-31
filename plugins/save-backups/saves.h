// the saves on the console
#pragma once
#include "files.h"
#include <string_view>

struct Save
{
    u64                 Id;    // of the game that it is from. it can be in the save of another title, see owners.h. that game has
                               // the id of its first edition then, whatever is installed, and else it's the title
    std::string         Key;   // whose it is in that game. for a folder
    u64                 Title; // that has it on the console
    bool                IsKnown; // or it isn't known which game it is from, and nobody may touch it
    std::string         Name, Tool; // of a game in another title, or empty
    std::string         Replaced;   // the game that runs in the title and can write into this save, which isn't its own. or empty
    u64                 SaveId;
    FsSaveDataAttribute Attribute;
};

struct SaveSpace
{
    s64 Data, Journal;
};

// a save that is closed when this goes out of scope. what wasn't committed is lost
class OpenSave
{
public:
    OpenSave() = default;
    OpenSave(const OpenSave&) = delete;
    ~OpenSave() { Close(); }

    // a game can't use its save while it's open here, and the other way around
    Result Open(const Save& save, bool is_read_only);
    void   Close();
    FsFileSystem Fs; // only while it's open

private:
    bool m_IsOpen = false;
};

// those of users, and those that all users share. not caches and what the system saves
Result      Saves_List(std::vector<Save>* out);
// false if another game was put in its title since it was listed. while it's open here, nothing else can change what is in it
bool        Saves_IsStillFrom(const Save& save);
Result      Saves_GetSpace(const Save& save, SaveSpace* out);
Result      Saves_Extend(const Save& save, const SaveSpace& space);
std::string Saves_GetUserName(const Save& save); // empty if it's shared, or if the user is gone

// a switch 2 edition runs with another id than the game it belongs to, and can use its save or have one of its own
constexpr bool IsSameGame(u64 a, u64 b) { return ((a ^ b) & 0x00FFFFFFFFFFFFFF) == 0; }

// a key is the user, and @ with the slot if it's the save of a game in another title
constexpr std::string_view GetUserKey(std::string_view key) { return key.substr(0, key.find('@')); }
