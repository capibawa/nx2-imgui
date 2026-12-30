// the saves on the console
#pragma once
#include "files.h"

struct Save
{
    u64                 Id;  // of the game
    std::string         Key; // whose it is in that game. for a folder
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
Result      Saves_GetSpace(const Save& save, SaveSpace* out);
Result      Saves_Extend(const Save& save, const SaveSpace& space);
std::string Saves_GetUserName(const Save& save); // empty if it's shared, or if the user is gone

// a switch 2 edition runs with another id than the game it belongs to, and can use its save
constexpr bool IsSameGame(u64 a, u64 b) { return ((a ^ b) & 0x00FFFFFFFFFFFFFF) == 0; }
