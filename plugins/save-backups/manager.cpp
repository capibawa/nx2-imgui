#include "manager.h"
#include "clock.h"
#include "game_names.h"
#include "nx2-imgui/overlay.h"
#include "start_thread.h"
#include <algorithm>
#include <atomic>
#include <iterator>
#include <utility>

static constexpr u64    AskMs = 500, AskOftenMs = 100; // which game runs, also while files are read
static constexpr u64    OpenPollMs = 50, ClosedPollMs = 500;
static constexpr u64    ShowAgainMs = 5000;
static constexpr int    InUseTries = 20;
static constexpr s64    InUseAgainNs = 250000000;
static constexpr int    Priority = 59;         // the lowest one, so that copying doesn't slow down the menu
static constexpr size_t StackSize = 0x20000;   // it goes into folders in folders

struct Seen
{
    u64 Id, At;
};

struct Task
{
    TaskType    Type;
    u64         Id;
    u32         Minutes;
    BackupPlace Place;
    std::string Label;
    bool        IsKept;
    SavePlace   Target; // to restore in, or without a key for the save it is from
};

static Thread            g_Thread;
static bool              g_IsStarted;
static std::atomic<bool> g_IsStopping;
static bool            (*g_ShowReport)(const Report& report);
static Mutex             g_Lock;
// these need the lock
static Manager           g_Manager;
static std::vector<Task> g_Tasks;
static std::vector<Report> g_Unshown; // the last one of each game
static Settings          g_WantedSettings;
static bool              g_IsOpen; // the menu
static bool              g_NeedsRead;

// only for the thread
static Library g_Library;
static bool    g_HasStarted;
static u64     g_Playing, g_PlayingSince, g_Running, g_AskedAt, g_ShowAt;
static std::vector<Seen> g_Seen; // which games ran after g_Playing, or 0 for none. they can come and go while files are copied

static u64 AskForGame(u64 max_age_ms)
{
    if (g_AskedAt == 0 || NowMs() >= g_AskedAt + max_age_ms)
    {
        g_Running = FindRunningGame();
        g_AskedAt = NowMs();
        if (g_Running != UnknownGame && g_Running != (g_Seen.empty() ? g_Playing : g_Seen.back().Id))
            g_Seen.push_back({ g_Running, g_AskedAt });
    }
    return g_Running;
}

// some games have theirs in two lines
static std::string GetName(u64 id)
{
    std::string name = GetGameName(id);
    std::replace_if(name.begin(), name.end(), [](char c) { return c == '\n' || c == '\r'; }, ' ');
    return name;
}

static std::string GetName(const Save& save) { return save.Name.empty() ? GetName(save.Title) : save.Name; }

// a tool has put the save of the title aside for another game, or that game can write into it
static bool IsReplaced(const Save& save) { return save.IsKnown && (!IsSameGame(save.Id, save.Title) || !save.Replaced.empty()); }

static CanGoOn WhileClosed(u64 title)
{
    return [title]
    {
        const u64 running = AskForGame(AskOftenMs);
        return !g_IsStopping && running != UnknownGame && !IsSameGame(running, title);
    };
}

static Settings GetSettings()
{
    mutexLock(&g_Lock);
    const Settings settings = g_WantedSettings;
    mutexUnlock(&g_Lock);
    return settings;
}

static void SetWorking(TaskType type, const std::string& game = "", int step = 0, int step_count = 0)
{
    mutexLock(&g_Lock);
    g_Manager.Working = type;
    g_Manager.WorkingOn = game;
    g_Manager.Step = step;
    g_Manager.StepCount = step_count;
    mutexUnlock(&g_Lock);
}

// if it isn't known what runs, it wasn't stopped by a game
static Outcome Explain(Outcome outcome) { return outcome == Outcome_Stopped && g_Running == UnknownGame ? Outcome_Failed : outcome; }

// the console still has the save for a moment after a game was closed
template<typename F> static Outcome Try(F&& run)
{
    Outcome outcome = run();
    const auto is_worth_trying = [&] { return outcome == Outcome_InUse || Explain(outcome) != outcome; };
    for (int i = 0; i < InUseTries && is_worth_trying() && !g_IsStopping; i++)
    {
        svcSleepThread(InUseAgainNs);
        outcome = run();
    }
    return Explain(outcome);
}

static void CheckIncomplete(const std::vector<Save>& saves, bool has_played)
{
    // it logs what fails, and those saves stay incomplete
    (void)Try([&] { return Backups_CheckIncomplete(&g_Library, saves, has_played, WhileClosed); });
}

// the user can have changed it while the new one was made. if the plugin stops, the next backup deletes it
static bool WillKeep(const BackupPlace& place)
{
    if (g_IsStopping)
        return true;
    mutexLock(&g_Lock);
    const bool will_keep = std::any_of(g_Tasks.begin(), g_Tasks.end(), [&](const Task& task) { return task.Type == Task_Edit && task.IsKept && task.Place == place; });
    mutexUnlock(&g_Lock);
    return will_keep;
}

static Outcome MakeOne(const Save& save, const std::string& name, Reason reason, u32 minutes, int count)
{
    Backup made;
    const Outcome outcome = Try([&] { return Backups_Make(&g_Library, save, name, reason, minutes, WhileClosed(save.Title), &made); });
    if (outcome == Outcome_Done && count != 0)
        Backups_DeleteOld(&g_Library, { save.Id, save.Key, made.Name }, count, WillKeep);
    return outcome;
}

static bool HasFailed(Outcome outcome) { return outcome != Outcome_Done && outcome != Outcome_Same && outcome != Outcome_NoSave && outcome != Outcome_Stopped; }

// a game can have a save for each user, and more of them in other titles. what was closed is a title, and its saves can be from
// different games. returns false if all of them are left out, or have another game in their place
static bool MakeForGame(const std::vector<Save>& saves, const Task& task, Report* report)
{
    const bool was_closed = task.Type == Task_Closed;
    const Settings settings = GetSettings();
    bool has_any = false, is_left_out = settings.IsLeftOut(task.Id), is_replaced = false;
    for (const Save& save : saves)
    {
        if (!IsSameGame(was_closed ? save.Title : save.Id, task.Id))
        {
            report->Replaced += IsSameGame(save.Title, task.Id);
            continue;
        }
        if (!save.Replaced.empty())
        {
            is_replaced = true;
            report->Replaced += !was_closed;
            continue;
        }
        if (was_closed && settings.IsLeftOut(save.Id))
        {
            is_left_out = true;
            continue;
        }
        const std::string name = GetName(save);
        SetWorking(task.Type, name);
        const Outcome outcome = MakeOne(save, name, was_closed ? Reason_Closed : Reason_Asked, task.Minutes, settings.Count);
        report->Done += outcome == Outcome_Done;
        // what failed is more important than what didn't. but one user can play while the save of another one is incomplete
        const auto get_rank = [&](Outcome outcome) { return was_closed && outcome == Outcome_Incomplete ? 1 : HasFailed(outcome) ? 4 : outcome == Outcome_Stopped ? 3 : outcome == Outcome_Done ? 2 : outcome == Outcome_Same ? 1 : 0; };
        if (has_any && get_rank(outcome) <= get_rank(report->Result))
            continue;
        report->Result = outcome;
        report->Id = save.Id;
        report->Game = name;
        has_any = true;
    }
    // some saves can have another game in their place. if the others have nothing new, those are what matters
    if (has_any && report->Replaced != 0 && (report->Result == Outcome_Same || report->Result == Outcome_NoSave))
        report->Result = Outcome_Replaced;
    if (!has_any)
        report->Result = was_closed ? Outcome_NoSave : Backups_ExplainMissing(g_Library, saves, task.Id);
    if (!has_any && !was_closed)
    {
        // the console doesn't know a game that was in another title
        const auto game = std::find_if(g_Library.begin(), g_Library.end(), [&](const GameBackups& game) { return IsSameGame(game.Id, task.Id); });
        report->Game = game != g_Library.end() ? Manager_GetName(*game) : GetName(task.Id);
    }
    if (!has_any && was_closed && is_replaced)
        Overlay_Log("%s was closed, but another game is in its place, so its saves aren't backed up", GetName(task.Id).c_str());
    return has_any || !was_closed || !(is_left_out || is_replaced);
}

static void MakeForAll(const std::vector<Save>& saves, Report* report)
{
    const Settings settings = GetSettings();
    report->Replaced = std::count_if(saves.begin(), saves.end(), [&](const Save& save) { return IsReplaced(save) && !settings.IsLeftOut(save.Title); });
    std::vector<Save> wanted;
    std::copy_if(saves.begin(), saves.end(), std::back_inserter(wanted), [&](const Save& save) { return save.Replaced.empty() && !settings.IsLeftOut(save.Id); });
    for (size_t i = 0; i < wanted.size() && !g_IsStopping; i++)
    {
        const Save& save = wanted[i];
        if (IsSameGame(AskForGame(AskMs), save.Title))
        {
            report->Skipped++;
            continue;
        }
        const std::string name = GetName(save);
        SetWorking(Task_MakeAll, name, i + 1, wanted.size());
        const Outcome outcome = MakeOne(save, name, Reason_Asked, 0, settings.Count);
        report->Done += outcome == Outcome_Done;
        report->Failed += HasFailed(outcome);
        report->Skipped += outcome == Outcome_Stopped;
        // no other one would fit either
        if (outcome == Outcome_CardFull)
        {
            report->Result = outcome;
            break;
        }
    }
}

// the menu doesn't show all of it, so this is how to find out what happened
static void LogResult(const Task& task, const Report& report)
{
    static constexpr const char* texts[] = { "done", "nothing has changed", "no save", "the game was started", "the save stays in use", "the sd card is full",
        "the files of the backup were changed", "the save is incomplete", "another game is in its place", "the game isn't in place", "it isn't clear which game has the save", "failed" };
    static_assert(Outcome_Failed + 1 == std::size(texts));
    const std::string name = report.Game.empty() ? GetName(report.Id) : report.Game;
    if (task.Type == Task_Closed)
        Overlay_Log("%s was closed after %u min, backing up: %s", name.c_str(), task.Minutes, texts[report.Result]);
    else if (task.Type == Task_Make)
        Overlay_Log("%s, backing up now: %s%s", name.c_str(), texts[report.Result], report.Result == Outcome_Done && report.Replaced != 0 ? ", but another game is in the place of a save" : "");
    else
        Overlay_Log("%s, restoring %s: %s%s%s", name.c_str(), task.Place.Name.c_str(), texts[report.Result],
            report.OldSave.empty() ? "" : ", the save from before is in ", report.OldSave.c_str());
}

// the console doesn't know all of the games that can have backups
static std::string GetName(const BackupPlace& place)
{
    const Backup* backup = Backups_Find(g_Library, place);
    return backup != nullptr && !backup->Game.empty() ? backup->Game : GetName(place.Id);
}

// without a type if there was nothing to do
static Report Run(const Task& task)
{
    Report report = { .Type = task.Type, .Result = Outcome_Done, .Id = task.Id != 0 ? task.Id : task.Place.Id };
    SetWorking(task.Type);
    std::vector<Save> saves;
    switch (task.Type)
    {
    case Task_Closed:
    case Task_Make:
    case Task_MakeAll:
        if (const Result rc = Saves_List(&saves); R_FAILED(rc))
        {
            Overlay_Log("can't list the saves: 0x%x", rc);
            report.Result = Outcome_Failed;
        }
        else if (task.Type == Task_MakeAll)
        {
            MakeForAll(saves, &report);
            Overlay_Log("backing up all: %d done, %d failed, %d of a running game, %d with another game in their place", report.Done, report.Failed, report.Skipped, report.Replaced);
        }
        else if (!MakeForGame(saves, task, &report))
            return {};
        if (task.Type != Task_MakeAll)
            LogResult(task, report);
        break;
    case Task_Restore:
        report.Game = GetName(task.Place);
        SetWorking(task.Type, report.Game);
        report.Result = Try([&]
        {
            const SavePlace target = task.Target.Key.empty() ? SavePlace{ task.Place.Id, task.Place.Key } : task.Target;
            return Backups_Restore(&g_Library, task.Place, target, report.Game, WhileClosed, &report.OldSave);
        });
        if (R_SUCCEEDED(Saves_List(&saves)))
            CheckIncomplete(saves, false);
        LogResult(task, report);
        break;
    case Task_Edit:   report.Result = Backups_Edit(&g_Library, task.Place, task.Label, task.IsKept) ? Outcome_Done : Outcome_Failed; break;
    case Task_Delete: report.Result = Backups_Delete(&g_Library, task.Place) ? Outcome_Done : Outcome_Failed; break;
    case Task_None:   break;
    }
    return report;
}

// without nx2-imgui, or if it's too old, they stay until the menu is opened
static void ShowReports()
{
    mutexLock(&g_Lock);
    std::vector<Report> reports = std::exchange(g_Unshown, {});
    mutexUnlock(&g_Lock);
    if (reports.empty())
        return;
    reports.erase(reports.begin(), std::find_if_not(reports.begin(), reports.end(), g_ShowReport));
    g_ShowAt = NowMs() + ShowAgainMs;
    mutexLock(&g_Lock);
    g_Unshown = std::move(reports);
    mutexUnlock(&g_Lock);
}

// a game that was closed and backed up without being asked, while the menu can still show what the user asked for. needs the lock
static void SetLastClosed(const Report& report)
{
    Report& last = g_Manager.Last;
    if (last.Type == Task_MakeAll && report.Result != Outcome_Stopped)
    {
        // it isn't left out anymore
        last.Skipped = 0;
        last.Done += report.Done;
    }
    const bool is_same_game = IsSameGame(last.Id, report.Id);
    if (report.Result == Outcome_Done && (last.Type == Task_None || last.Type == Task_Closed || is_same_game))
        last = report;
    else if (last.Type == Task_Closed && is_same_game)
        last = {};
}

static void Finish(const Report& report, bool was_asked)
{
    mutexLock(&g_Lock);
    g_Manager.Working = Task_None;
    if (report.Type == Task_None)
    {
        // what was done before it
        if (g_Tasks.empty())
            g_Manager.Games = g_Library;
        mutexUnlock(&g_Lock);
        return;
    }
    const bool restores = report.Type == Task_Restore, is_change = report.Type == Task_Edit || report.Type == Task_Delete;
    if (report.Type == Task_Closed && !HasFailed(report.Result))
        SetLastClosed(report);
    // changes that show themselves
    else if (!is_change || report.Result != Outcome_Done)
        g_Manager.Last = report;
    // the menu shows it, or the user has closed it since
    const bool is_news = !is_change && (!was_asked || !g_IsOpen);
    const bool is_important = HasFailed(report.Result) || report.Failed != 0 || (restores && report.Result != Outcome_Same);
    const bool shows = (restores && report.Result == Outcome_Incomplete) || (is_news && (is_important || (report.Result == Outcome_Done && g_WantedSettings.ShowsMessages)));
    if (!is_change)
        std::erase_if(g_Unshown, [&](const Report& old) { return IsSameGame(old.Id, report.Id); });
    if (shows)
        g_Unshown.push_back(report);
    // or the menu has changed its own list already, and the next tasks aren't done yet
    if (g_Tasks.empty())
        g_Manager.Games = g_Library;
    mutexUnlock(&g_Lock);
    if (shows)
        ShowReports();
}

// restoring was cut off. it isn't finished without asking, as the game can have been played without the plugin since
static void ShowIncomplete()
{
    for (const GameBackups& game : g_Library)
        for (const SaveBackups& save : game.Saves)
            if (save.IsIncomplete)
            {
                const std::string name = Manager_GetName(game);
                Overlay_Log("the save of %s is incomplete, as restoring it was cut off", name.c_str());
                Finish({ .Type = Task_Restore, .Result = Outcome_Incomplete, .Id = game.Id, .Game = name }, false);
            }
}

// which games have a save now, and which one is played. returns false if they can't be read
static bool ReadTargets(std::vector<Save>* out)
{
    std::vector<Save> saves;
    const Result rc = Saves_List(&saves);
    if (R_FAILED(rc))
        Overlay_Log("can't list the saves: 0x%x", rc);
    std::vector<Target> targets;
    std::vector<ReplacedSave> replaced;
    bool is_clear = R_SUCCEEDED(rc);
    u64 playing = g_Playing;
    std::string name = g_Playing != 0 ? GetName(g_Playing) : "";
    for (const Save& save : saves)
    {
        if (save.IsKnown && save.Replaced.empty())
            targets.push_back({ { save.Id, save.Key }, save.Tool });
        if (IsReplaced(save))
            replaced.push_back({ { save.Title, std::string(GetUserKey(save.Key)) }, save.Replaced.empty() ? GetName(save) : save.Replaced });
        is_clear = is_clear && save.IsKnown;
        if (g_Playing != 0 && IsSameGame(save.Title, g_Playing) && save.IsKnown && save.Id != save.Title)
        {
            playing = save.Id;
            name = GetName(save);
        }
    }
    mutexLock(&g_Lock);
    g_Manager.Running = g_Playing;
    g_Manager.Playing = playing;
    g_Manager.RunningName = name;
    g_Manager.Targets = std::move(targets);
    g_Manager.Replaced = std::move(replaced);
    g_Manager.IsClear = is_clear;
    mutexUnlock(&g_Lock);
    *out = std::move(saves);
    return R_SUCCEEDED(rc);
}

static void FindClosedGames()
{
    AskForGame(AskMs);
    bool was_closed = false, can_list = false;
    std::vector<Save> saves;
    for (const Seen& seen : std::exchange(g_Seen, {}))
    {
        const u64 closed = std::exchange(g_Playing, seen.Id), since = std::exchange(g_PlayingSince, seen.At);
        was_closed |= closed != 0;
        can_list = ReadTargets(&saves);
        mutexLock(&g_Lock);
        if (closed != 0 && g_WantedSettings.BacksUp)
            g_Tasks.push_back({ .Type = Task_Closed, .Id = closed, .Minutes = (u32)((seen.At - since) / 60000) });
        mutexUnlock(&g_Lock);
    }
    if (!was_closed || !can_list)
        return;
    CheckIncomplete(saves, true);
    mutexLock(&g_Lock);
    if (g_Tasks.empty())
        g_Manager.Games = g_Library;
    mutexUnlock(&g_Lock);
}

static void Read(bool is_start)
{
    const bool can_read = Backups_Read(&g_Library, [] { return !g_IsStopping; });
    const std::string now = Backups_GetTime();
    std::vector<Save> saves;
    if (ReadTargets(&saves)) // a game can have been put in another title since
        CheckIncomplete(saves, is_start); // the console can have been turned off in a game
    mutexLock(&g_Lock);
    if (g_Tasks.empty())
        g_Manager.Games = g_Library;
    g_Manager.IsRead = true;
    g_Manager.CanRead = can_read;
    g_Manager.Now = now;
    mutexUnlock(&g_Lock);
}

// returns how long to wait
static u64 RunOnce()
{
    const bool has_started = std::exchange(g_HasStarted, true);
    if (!has_started)
        Read(true); // removes backups that aren't complete, too
    FindClosedGames();
    if (!has_started)
        ShowIncomplete();
    if (NowMs() >= g_ShowAt)
        ShowReports();
    mutexLock(&g_Lock);
    const bool is_open = g_IsOpen;
    const bool has_task = !g_Tasks.empty();
    Task task = {};
    if (has_task)
    {
        task = g_Tasks.front();
        g_Tasks.erase(g_Tasks.begin());
    }
    const bool needs_read = !has_task && std::exchange(g_NeedsRead, false);
    mutexUnlock(&g_Lock);
    if (has_task)
        Finish(Run(task), task.Type != Task_Closed);
    else if (needs_read)
        Read(false);
    return has_task ? 0 : is_open ? OpenPollMs : ClosedPollMs;
}

static void RunThread(void*)
{
    while (!g_IsStopping)
        svcSleepThread(RunOnce() * 1000000);
}

Result Manager_Start(bool (*show_report)(const Report& report))
{
    g_ShowReport = show_report;
    const Result rc = StartThread(&g_Thread, RunThread, nullptr, StackSize, Priority);
    g_IsStarted = R_SUCCEEDED(rc);
    return rc;
}

void Manager_Stop()
{
    g_IsStopping = true;
    if (g_IsStarted)
        (void)svcWaitSynchronizationSingle(g_Thread.handle, UINT64_MAX);
}

void Manager_Set(const Settings& settings)
{
    mutexLock(&g_Lock);
    g_WantedSettings = settings;
    mutexUnlock(&g_Lock);
}

void Manager_Open()
{
    mutexLock(&g_Lock);
    g_Manager.Last = {};
    const auto failed = std::find_if(g_Unshown.rbegin(), g_Unshown.rend(), [](const Report& report) { return report.Result != Outcome_Done || report.Failed != 0; });
    if (failed != g_Unshown.rend())
    {
        g_Manager.Last = std::move(*failed);
        g_Unshown.erase(std::next(failed).base());
    }
    g_NeedsRead = g_IsOpen = true;
    mutexUnlock(&g_Lock);
}

void Manager_Close()
{
    mutexLock(&g_Lock);
    g_IsOpen = false;
    mutexUnlock(&g_Lock);
}

Manager& Manager_Lock()
{
    mutexLock(&g_Lock);
    return g_Manager;
}

void Manager_Unlock() { mutexUnlock(&g_Lock); }

static void Add(Task task)
{
    g_Manager.Last = {};
    g_Tasks.push_back(std::move(task));
}

void Manager_Dismiss() { g_Manager.Last = {}; }
void Manager_Make(u64 id) { Add({ .Type = Task_Make, .Id = id }); }
void Manager_MakeAll() { Add({ .Type = Task_MakeAll }); }
void Manager_Restore(const BackupPlace& place, const SavePlace& target) { Add({ .Type = Task_Restore, .Place = place, .Target = target }); }

// calls change with the list that has it
template<typename F> static void Change(const BackupPlace& place, F&& change)
{
    for (GameBackups& game : g_Manager.Games)
        for (SaveBackups& save : game.Saves)
            if (save.Id == place.Id && save.Key == place.Key)
                change(save.Backups);
}

void Manager_Edit(const BackupPlace& place, const std::string& label, bool is_kept)
{
    Change(place, [&](std::vector<Backup>& backups)
    {
        for (Backup& backup : backups)
            if (backup.Name == place.Name)
            {
                backup.Label = label;
                backup.IsKept = is_kept;
            }
    });
    Add({ .Type = Task_Edit, .Place = place, .Label = label, .IsKept = is_kept });
}

void Manager_Delete(const BackupPlace& place)
{
    Change(place, [&](std::vector<Backup>& backups) { std::erase_if(backups, [&](const Backup& backup) { return backup.Name == place.Name; }); });
    std::erase_if(g_Manager.Games, [](const GameBackups& game)
    {
        return std::all_of(game.Saves.begin(), game.Saves.end(), [](const SaveBackups& save) { return save.Backups.empty(); });
    });
    Add({ .Type = Task_Delete, .Place = place });
}

std::string Manager_GetName(const GameBackups& game)
{
    const Backup* newest = nullptr;
    for (const SaveBackups& save : game.Saves)
        if (!save.Backups.empty() && (newest == nullptr || newest->Name < save.Backups.front().Name))
            newest = &save.Backups.front();
    return newest != nullptr ? newest->Game : "";
}

bool Manager_IsRunning(u64 id) { return IsSameGame(g_Manager.Running, id) || IsSameGame(g_Manager.Playing, id); }
