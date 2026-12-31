// SeedSwap, nx2-layered and nx2-flow run a game in the place of an installed title, and put its save into the save of that title.
// the console doesn't know about it, so this reads whose save it is from their files
#pragma once
#include "files.h"
#include <optional>

struct Owner
{
    bool        IsKnown = true; // or a tool has started something and not finished it, or its files can't be read
    u64         Id = 0;         // of the first edition of the game, or 0 if it's the title itself
    std::string Slot;           // which save of the game it is. for a folder, and empty for the title itself
    std::string Name, Tool;     // for the menu. the name can be empty
    std::string Replaced;       // a game that runs in the title without a save of its own there, so it can write into this one. or empty

    bool operator==(const Owner&) const = default;
};

// what the files say now. they can change at any time
class Owners
{
public:
    explicit Owners(FsFileSystem* sd);
    // of a save of a user, or without one if all of them share it. that is never swapped
    Owner Find(u64 title, const AccountUid* user, int index) const;

private:
    enum Swap
    {
        Swap_No,
        Swap_Yes,
        Swap_Shared, // the game uses the save of the title, or it isn't known that it doesn't
        Swap_Unknown,
    };

    // of nx2-layered or nx2-flow
    struct Place
    {
        Swap  Swaps = Swap_Unknown; // also while it does it, or if that was cut off
        u64   Title = 0;  // or 0 if the file can't be read
        u64   Folder = 0; // with the files of the game. another edition of the title can have it
        bool  HasKept = false; // what was in that folder before
        Owner Game;
    };

    std::optional<Place> ReadLayered(const std::string& root) const;
    std::optional<Place> ReadFlow() const;
    void  ReadGame(const std::string& home, const std::string& slot, const char* tool, Place* out) const;
    bool  HasOwnSlot(const std::string& settings) const;
    bool  IsInPlace(const Place& place) const;
    bool  IsGone(const Place& place) const;
    void  ReadSeedSwap();
    Owner FindSeedSwap(u64 title, const AccountUid* user, bool is_covered) const;
    bool  HasFolder(u64 title, const char* end = "") const;

    FsFileSystem*            m_Sd;
    std::vector<std::string> m_Folders; // of the titles that kaihen changes
    bool                     m_CanRead = true; // those
    std::vector<Place>       m_Places;
    // of seedswap
    std::string              m_Data; // its folder, or empty if it isn't used
    std::string              m_State;
    std::optional<AccountUid> m_PlayUser; // the only one whose save is swapped
    bool                     m_HasState = false, m_CanReadState = true, m_IsSwitching = false;
};
