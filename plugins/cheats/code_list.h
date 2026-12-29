// the cheat codes for the running game, from a file on the sd card. the helper in the game runs those that are on
#pragma once
#include "code_file.h"
#include "nx2-imgui/game.h"

struct ListedCheat : CodeCheat
{
    u32  Id; // of its name and codes
    bool IsOn;
};

// of the file with the selection that was saved
enum SaveState
{
    SaveState_Unread,
    SaveState_Missing, // nothing was saved yet
    SaveState_Loaded,
    SaveState_Invalid, // a line isn't the id of a cheat
    SaveState_ReadError,
};

struct CodeList
{
    std::string              Path; // empty if the version of the game isn't known
    bool                     HasFile, HasError; // the error is that it can't be read
    std::vector<ListedCheat> Cheats;
    std::vector<size_t>      Saved;   // the indexes of those that loading turns on
    bool                     IsSaved; // they are the ones that are on
    SaveState                SavedState;
    std::string              SavedPath;   // what was read for it
    int                      InvalidLine; // for SaveState_Invalid. counts from 1

    // or saving would replace what is in the file
    bool CanUseSaved() const { return SavedState == SaveState_Missing || SavedState == SaveState_Loaded; }
};

// link is the address of a CheatLink. call it once the helper was found, it may already run some. false if it can't be read
bool CodeList_Connect(Game& game, u64 link, u64 program_id);
// gives the helper what has changed
void CodeList_Update(Game& game, u64 link);
// call it again when the file may have changed. not while a Game is open, the sd card can be slow
void CodeList_Read();
const CodeList& CodeList_Get();
// false if there are too many
bool CodeList_SetOn(size_t index, bool is_on);
// those that are on, for this version of the game. false if they can't be written, or if what was saved before can't be read
bool CodeList_Save();
// turns the others off. false if there are too many, they can need more than before if the file has changed.
// also if what was saved can't be read
bool CodeList_Load();
// after the file with the selection was corrected. doesn't turn anything on or off
void CodeList_RetrySaved();
