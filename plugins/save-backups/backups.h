// the backups on the sd card. each one is a folder, /config/nx2-imgui-save-backups/backups/<game>/<save>/<date and time>, with the
// files of the save in files/ and what is known about it in info.ini. <game> is the one that the save is from, also if it was in the
// save of another title. a folder that isn't complete, or is about to be deleted, ends
// with .tmp. while a save is replaced, restoring.txt is next to its backups. it stays if the power goes out, as only a part of the
// save can be there then. half.txt says what was in it, to find out if the game has saved since
#pragma once
#include "saves.h"
#include <optional>

enum Reason
{
    Reason_Closed, // the game
    Reason_Asked,
    Reason_Restoring, // another backup
    Reason_Incomplete, // the same, but an earlier restore was cut off. or the game was played without the plugin since
};

struct Backup
{
    std::string Name; // of its folder, the local time
    std::string Label; // from the user, or empty
    std::string Game, User;
    std::string Tool; // that had the game in another title, or empty
    Reason      Made;
    u32         Minutes; // how long the game was played before it, or 0
    Contents    What;
    bool        HasHash; // without one, it can be restored after its files were changed
    SaveSpace   Space;   // that the save had. 0 if it isn't known
    bool        IsKept;  // also when there are too many
};

struct SaveBackups
{
    u64                 Id; // with the key, its folder. the editions of a game can each have a save
    std::string         Key;
    std::vector<Backup> Backups; // the newest one first. only empty if it's incomplete, and another save of the game has some
    bool                IsIncomplete; // only a part of the save was replaced
    std::optional<Contents> Half; // what was in it then, if that could be read since
    bool                HasUnread;    // backups that are there but can't be read
};

// all editions of a game
struct GameBackups
{
    u64                      Id; // of one of them
    std::vector<SaveBackups> Saves;
};

using Library = std::vector<GameBackups>;

struct SavePlace
{
    u64         Id;
    std::string Key;

    bool operator==(const SavePlace&) const = default;
};

struct BackupPlace
{
    u64         Id;
    std::string Key, Name;

    bool operator==(const BackupPlace&) const = default;
};

enum Outcome
{
    Outcome_Done,
    Outcome_Same,       // there is a backup of that already, or the save is like the backup
    Outcome_NoSave,     // or an empty one
    Outcome_Stopped,    // the game was started, or the plugin stops
    Outcome_InUse,
    Outcome_CardFull,
    Outcome_Changed,    // the files of the backup aren't those that were backed up
    Outcome_Incomplete, // only a part of the save was replaced
    Outcome_Replaced,   // another game is in its title now
    Outcome_NotInPlace, // it was in another title, and is in none now
    Outcome_Unclear,    // it isn't known which game the save is from, or that has changed meanwhile
    Outcome_Failed,
};

// all of these are only for one thread, and log what fails

// what is in the library already isn't read again
bool          Backups_Read(Library* library, const CanGoOn& can_go_on);
const Backup* Backups_Find(const Library& library, const BackupPlace& place);
// out is the backup with what is in the save now, a new one or one that was there. not if it fails, and without a name if the save is empty
// why a game has no save that can be backed up, or a place none to restore in
Outcome       Backups_ExplainMissing(const Library& library, const std::vector<Save>& saves, u64 id);
Outcome       Backups_Make(Library* library, const Save& save, const std::string& game, Reason reason, u32 minutes, const CanGoOn& can_go_on, Backup* out);
// all but max_count of the save, and those that are kept or that is_wanted returns true for
void          Backups_DeleteOld(Library* library, const BackupPlace& newest, int max_count, const std::function<bool(const BackupPlace&)>& is_wanted);
// into that save, of the same game and user. backs up what is there first. out_old is the name of the backup with it, or
// empty if it was empty or incomplete. get_can_go_on is asked with the title that has the save
Outcome       Backups_Restore(Library* library, const BackupPlace& place, const SavePlace& target, const std::string& game, const std::function<CanGoOn(u64)>& get_can_go_on, std::string* out_old);
bool          Backups_Edit(Library* library, const BackupPlace& place, const std::string& label, bool is_kept);
bool          Backups_Delete(Library* library, const BackupPlace& place);

// a save stays incomplete until something else is in it than right after the restore, as its game has saved since then. that it was
// started isn't enough, it can be another user who played. saves are those that are there now, and the title is asked for like above.
// has_played is false if no game can have saved since the last time. a tool can be replacing the save then, before it says so
Outcome       Backups_CheckIncomplete(Library* library, const std::vector<Save>& saves, bool has_played, const std::function<CanGoOn(u64)>& get_can_go_on);

// "2026-12-30 19.05.12", or empty if the clock can't be read
std::string   Backups_GetTime();
