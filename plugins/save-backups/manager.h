// backs up saves when games are closed, and does what the menu asks for, in a thread
#pragma once
#include "backups.h"
#include "running_game.h"
#include "settings.h"

enum TaskType
{
    Task_None,
    Task_Closed, // a game, it's backed up without being asked
    Task_Make,
    Task_MakeAll,
    Task_Restore,
    Task_Edit, // its name, or if it's kept
    Task_Delete,
};

struct Report
{
    TaskType    Type; // or none yet
    Outcome     Result;
    u64         Id; // of the game
    std::string Game;
    std::string OldSave; // for Task_Restore, the backup with the save from before, or empty
    int         Done, Failed, Skipped; // in saves. those of a running game are skipped. the last two are only for Task_MakeAll
    int         Replaced; // the saves with another game in their place, for Task_Make and Task_MakeAll
};

// that a backup can be restored in now
struct Target
{
    SavePlace   Place;
    std::string Tool;
};

// a save of a title that a tool has put aside for another game
struct ReplacedSave
{
    SavePlace   Place;
    std::string User, Game; // the user can be empty. the game is the other one
};

struct Manager
{
    bool        IsRead, CanRead; // if it can't, some can still be there
    Library     Games;
    u64         Running;    // the title, or 0
    u64         Playing;    // the game. it can be in the place of that title
    std::string RunningName; // of the game
    std::vector<Target> Targets;
    std::vector<ReplacedSave> Replaced;
    bool        IsClear;    // it's known which game each save is from
    std::string Now;        // like the names of backups, or empty
    TaskType    Working;    // what it does now
    std::string WorkingOn;  // a game
    int         Step, StepCount; // of Task_MakeAll
    Report      Last;       // since the menu was opened, or something that failed before and couldn't be shown
};

// show_report is for what the menu doesn't show, like after a game was closed. it's called in the thread, without the lock,
// and again later if it returns false
Result   Manager_Start(bool (*show_report)(const Report& report));
// waits until a save that is partly replaced is complete. everything else stops right away
void     Manager_Stop();
void     Manager_Set(const Settings& settings);
void     Manager_Open(); // when the menu is opened
void     Manager_Close();
// nothing changes it until Manager_Unlock()
Manager& Manager_Lock();
void     Manager_Unlock();
// these need the lock
void     Manager_Dismiss(); // the last report
void     Manager_Make(u64 id);
void     Manager_MakeAll();
void     Manager_Restore(const BackupPlace& place, const SavePlace& target);
void     Manager_Edit(const BackupPlace& place, const std::string& label, bool is_kept);
void     Manager_Delete(const BackupPlace& place);
// the name that was there when it was backed up. games can be gone
std::string Manager_GetName(const GameBackups& game);
bool     Manager_IsRunning(u64 id);
