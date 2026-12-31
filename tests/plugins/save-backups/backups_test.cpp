// backs up and restores saves of a fake console, also when the power goes out, the game starts or something fails in between

#include "../../check.h"
#include <algorithm>
#include <stdarg.h>
#include "../../../plugins/save-backups/manager.cpp"
#include "../../../plugins/save-backups/owners.h"
#include "fake_console.h"

static constexpr u64 Rally = 0x0100000000010000, Umberfall = 0x0400000000020000, UmberfallSave = 0x0100000000020000, Bay = 0x0100000000030000;
static const std::string Root = "/config/nx2-imgui-save-backups";

static std::string g_LastLog;
static int g_ClosedGames; // in the log
void Overlay_Log(const char* format, ...)
{
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    g_LastLog = text;
    g_ClosedGames += g_LastLog.find(" was closed ") != std::string::npos;
}
static bool g_HasMessage;
static Report g_Message; // the last one
static bool g_CanShow = true;
static bool ShowMessage(const Report& report)
{
    if (!g_CanShow)
        return false;
    g_HasMessage = true;
    g_Message = report;
    return true;
}

static std::string MakeData(size_t size, int seed)
{
    std::string data(size, 0);
    for (size_t i = 0; i < size; i++)
        data[i] = (char)((i * 7 + seed) >> (i % 3));
    return data;
}

static Tree GetFiles(int seed)
{
    return { { "/slot0", std::nullopt }, { "/slot0/save.dat", MakeData(150000, seed) }, { "/slot0/empty", std::nullopt }, { "/system.bin", MakeData(100, seed) }, { "/none", "" } };
}
static Tree GetOtherFiles(int seed) { return { { "/new", std::nullopt }, { "/new/a", MakeData(90000, seed) }, { "/system.bin", MakeData(40, seed) } }; }

static void SetSave(const Tree& files, size_t save = 0) { g_Saves[save].Now = g_Saves[save].Committed = files; }

// starts all over
static void Reset()
{
    Reboot();
    g_Sd = {};
    g_Sd.Now["/config"] = std::nullopt;
    g_Saves.clear();
    g_Program = 0;
    g_HasMisusedSave = g_LosesWrites = g_LosesCardWrites = g_IsStorageFull = g_HasUnmarkedCommit = g_WasCommittedAtStep = false;
    g_OnRead = nullptr;
    g_Clock = 1798657512;
    g_InUse = 0;
    g_WantedSettings = {};
}

// the plugin starts again
static void Restart()
{
    Reboot();
    g_Library.clear();
    g_Tasks.clear();
    g_Seen.clear();
    g_Unshown.clear();
    g_Manager = {};
    g_ShowReport = ShowMessage;
    g_HasStarted = g_NeedsRead = g_IsStopping = g_IsOpen = g_HasMessage = false;
    g_Playing = g_PlayingSince = g_Running = g_AskedAt = g_ShowAt = 0;
}

static void Run(int count = 5)
{
    while (count-- > 0)
        g_Ns += RunOnce() * 1000000 + 500000000;
}

static void Play(u64 title)
{
    g_Clock += 60;
    g_Program = title;
    Run();
    g_Program = 0;
    Run();
}

// a game, and what it saves
static void PlayAndSave(u64 title, const Tree& files, size_t save = 0)
{
    g_Clock += 60;
    g_Program = title;
    Run();
    SetSave(files, save);
    g_Program = 0;
    Run();
}

static const SaveBackups* FindSave(u64 id, const std::string& key)
{
    for (const GameBackups& game : g_Library)
        for (const SaveBackups& save : game.Saves)
            if (save.Id == id && save.Key == key)
                return &save;
    return nullptr;
}

static Report RunTask(const Task& task)
{
    mutexLock(&g_Lock);
    g_Tasks.push_back(task);
    mutexUnlock(&g_Lock);
    Run();
    return g_Manager.Last;
}
static Outcome MakeNow(u64 id)
{
    g_Clock += 60;
    return RunTask({ .Type = Task_Make, .Id = id }).Result;
}

static const std::vector<Backup>& GetBackups(u64 id = Rally, size_t save = 0)
{
    static const std::vector<Backup> none;
    for (const GameBackups& game : g_Library)
        if (game.Id == id && save < game.Saves.size())
            return game.Saves[save].Backups;
    return none;
}
static BackupPlace GetPlace(size_t index, u64 id = Rally)
{
    for (const GameBackups& game : g_Library)
        if (game.Id == id)
            return { id, game.Saves[0].Key, game.Saves[0].Backups[index].Name };
    return {};
}
static std::string GetFolder(const BackupPlace& place)
{
    char id[17];
    snprintf(id, sizeof(id), "%016lx", (unsigned long)place.Id);
    return Root + "/backups/" + id + "/" + place.Key + "/" + place.Name;
}
static Tree GetBackupFiles(const BackupPlace& place)
{
    Tree files;
    const std::string folder = GetFolder(place) + "/files";
    for (const auto& [path, data] : g_Sd.Now)
        if (IsBelow(path, folder))
            files[path.substr(folder.size())] = data;
    return files;
}

// all that are listed can be restored, and nothing else is left. a restoring.txt.tmp isn't used
static bool AreBackupsComplete()
{
    Library read;
    if (!Backups_Read(&read, [] { return true; }))
        return false;
    for (const GameBackups& game : read)
        for (const SaveBackups& save : game.Saves)
            for (const Backup& backup : save.Backups)
            {
                Contents contents;
                const std::string folder = GetFolder({ game.Id, save.Key, backup.Name }) + "/files";
                if (R_FAILED(Files_ReadContents({ fsdevGetDeviceFileSystem("sdmc"), folder }, [] { return true; }, &contents)) || contents != backup.What)
                    return false;
            }
    return std::none_of(g_Sd.Now.begin(), g_Sd.Now.end(), [](const auto& entry) { return entry.first.ends_with(".tmp") && !entry.first.ends_with("/restoring.txt.tmp"); });
}
static bool IsClean() { return g_OpenFiles == 0 && g_OpenClocks == 0 && g_OpenAccounts == 0 && std::none_of(g_Saves.begin(), g_Saves.end(), [](const FakeDisk& save) { return save.IsOpen; }); }
static bool HasBackupOf(const Tree& files)
{
    return std::any_of(GetBackups().begin(), GetBackups().end(), [&](const Backup& backup) { return GetBackupFiles({ Rally, g_Library[0].Saves[0].Key, backup.Name }) == files; });
}
static bool HasMarker() { return std::any_of(g_Sd.Now.begin(), g_Sd.Now.end(), [](const auto& entry) { return entry.first.ends_with("/restoring.txt"); }); }
// the one that was made last in the menu, of the first save
static BackupPlace FindBackupOf(const Tree& files)
{
    for (size_t i = 0; i < GetBackups().size(); i++)
        if (GetBackupFiles(GetPlace(i)) == files)
            return GetPlace(i);
    return {};
}

static void TestMake()
{
    Reset();
    Restart();
    AddSave(Rally, 1, GetFiles(1));
    Check(MakeNow(Rally) == Outcome_Done && GetBackups().size() == 1, "a save is backed up");
    const Backup backup = GetBackups()[0];
    Check(backup.Name == "2026-12-30 19.06.12" && backup.User == "Mia" && backup.Game == "Pepper Rally" && backup.What.Size == 150100 && backup.What.Files == 3, "with its time, user and size");
    Check(GetBackupFiles(GetPlace(0)) == GetFiles(1), "with all files and folders");
    Check(IsClean(), "nothing stays open");
    Check(MakeNow(Rally) == Outcome_Same && GetBackups().size() == 1, "not again if nothing has changed");
    SetSave(GetFiles(2));
    Check(MakeNow(Rally) == Outcome_Done && GetBackups().size() == 2 && GetBackups()[0].Name > GetBackups()[1].Name, "but if it has, the newest one is first");
    g_Saves[0].Now = g_Saves[0].Committed = { { "/slot1", std::nullopt }, { "/slot1/save.dat", MakeData(150000, 2) }, { "/slot1/empty", std::nullopt }, { "/system.bin", MakeData(100, 2) }, { "/none", "" } };
    Check(MakeNow(Rally) == Outcome_Done && GetBackups().size() == 3, "also if only a folder has another name");
    const Library before = g_Library;
    Restart();
    Run();
    Check(GetBackups().size() == 3 && GetBackups()[1].What == before[0].Saves[0].Backups[1].What && GetBackups()[1].User == "Mia" && GetBackups()[1].Space.Data == 0x100000, "they are there after a restart");

    g_Saves[0].Now = g_Saves[0].Committed = { { "/empty", std::nullopt } };
    Check(MakeNow(Rally) == Outcome_NoSave, "a save without files isn't backed up");
    Check(MakeNow(Bay) == Outcome_NoSave, "a game without a save neither");
    SetSave(GetFiles(4));
    g_ClockFailures = 3;
    Check(MakeNow(Rally) == Outcome_Done, "the clock can fail for a moment");
    g_Clock -= 60;
    SetSave(GetFiles(5));
    Check(MakeNow(Rally) == Outcome_Done && GetBackups()[0].Name.ends_with("-2") && AreBackupsComplete(), "two at the same time have different names");
    g_AtStep = AtStep_CardFull;
    g_StepsLeft = 4;
    SetSave(GetFiles(6));
    Check(MakeNow(Rally) == Outcome_CardFull && AreBackupsComplete() && GetBackups().size() == 5, "the sd card can be full");

    const size_t count = GetBackups().size();
    g_OnRead = []
    {
        if (std::any_of(g_Sd.Now.begin(), g_Sd.Now.end(), [](const auto& entry) { return entry.first.ends_with(".tmp/files"); }))
            SetSave(GetFiles(7));
    };
    Check(MakeNow(Rally) == Outcome_Failed && GetBackups().size() == count && AreBackupsComplete(), "a save that changes while it's copied isn't a backup");
    g_OnRead = nullptr;
    Check(MakeNow(Rally) == Outcome_Done, "it's one later");
    g_Sd.Now[GetFolder(GetPlace(0)) + "/files/system.bin"] = "damaged";
    Check(MakeNow(Rally) == Outcome_Done && GetBackupFiles(GetPlace(0)) == GetFiles(7), "a damaged backup doesn't count as one");
    Check(MakeNow(Rally) == Outcome_Same, "but the new one does");
}

static void TestUsers()
{
    Reset();
    Restart();
    AddSave(Rally, 1, GetFiles(1));
    AddSave(Rally, 2, GetFiles(1));
    AddSave(Rally, 0, GetFiles(1), FsSaveDataType_Device);
    AddSave(Rally, 0, GetFiles(1), FsSaveDataType_Bcat);
    AddSave(Rally, 0, GetFiles(1), FsSaveDataType_Cache);
    MakeNow(Rally);
    Check(g_Library.size() == 1 && g_Library[0].Saves.size() == 3 && GetBackups(Rally, 1)[0].User == "Ben" && GetBackups(Rally, 2)[0].User.empty(), "each user has a save, and one is for all of them");
    SetSave(GetFiles(2), 1);
    MakeNow(Rally);
    Check(GetBackups(Rally, 0).size() == 1 && GetBackups(Rally, 1).size() == 2, "only the one that has changed is backed up again");
    SetSave(GetFiles(3));
    const Tree other = g_Saves[1].Now;
    RunTask({ .Type = Task_Restore, .Place = GetPlace(0) });
    Check(g_Saves[0].Now == GetFiles(1) && g_Saves[1].Now == other, "restoring one leaves the others alone");
}

static void TestCount()
{
    Reset();
    Restart();
    AddSave(Rally, 1, GetFiles(0));
    g_WantedSettings.Count = 3;
    for (int i = 0; i < 3; i++)
    {
        SetSave(GetFiles(i));
        MakeNow(Rally);
    }
    const BackupPlace first = GetPlace(2), second = GetPlace(1);
    Check(RunTask({ .Type = Task_Edit, .Place = first, .Label = "a = b, boß", .IsKept = true }).Type != Task_Edit && Backups_Find(g_Library, first)->IsKept, "a backup can be kept");
    for (int i = 3; i < 6; i++)
    {
        SetSave(GetFiles(i));
        MakeNow(Rally);
    }
    Check(GetBackups().size() == 4 && Backups_Find(g_Library, first) != nullptr && Backups_Find(g_Library, second) == nullptr && AreBackupsComplete(), "the oldest ones are deleted, but not the kept one");
    Restart();
    Run();
    Check(Backups_Find(g_Library, first) != nullptr && Backups_Find(g_Library, first)->IsKept, "it's still kept after a restart");
    Check(Backups_Find(g_Library, first)->Label == "a = b, boß" && Backups_Find(g_Library, GetPlace(0))->Label.empty(), "and has its name");
    const BackupPlace edited = GetPlace(GetBackups().size() - 2);
    std::string& info = *g_Sd.Now[GetFolder(edited) + "/info.ini"];
    info.replace(info.find("keep = 0"), 8, "keep = 1");
    SetSave(GetFiles(8));
    MakeNow(Rally);
    Check(Backups_Find(g_Library, edited) != nullptr && Backups_Find(g_Library, edited)->IsKept, "one can be kept by hand too");
    // the oldest one is about to be deleted when the user keeps it
    const auto last = std::find_if(GetBackups().rbegin(), GetBackups().rend(), [](const Backup& backup) { return !backup.IsKept; });
    const BackupPlace oldest_one = { Rally, g_Library[0].Saves[0].Key, last->Name };
    SetSave(GetFiles(12));
    g_OnRead = [&]
    {
        if (std::exchange(g_OnRead, nullptr))
            Manager_Edit(oldest_one, "mine", true);
    };
    MakeNow(Rally);
    Check(Backups_Find(g_Library, oldest_one) != nullptr && Backups_Find(g_Library, oldest_one)->IsKept, "or while a new one is made");
    g_Tasks = { { .Type = Task_Edit, .Place = oldest_one, .IsKept = true }, { .Type = Task_Edit, .Place = edited } };
    Check(WillKeep(oldest_one) && !WillKeep(edited) && !WillKeep(GetPlace(0)), "but not another one, or one that only gets a name");
    g_Tasks.clear();
    g_Clock = 1000000000; // 2001
    SetSave(GetFiles(9));
    MakeNow(Rally);
    Check(GetBackups().back().What.Size != 0 && GetBackups().back().Name.starts_with("2001") && GetBackupFiles(GetPlace(GetBackups().size() - 1)) == GetFiles(9), "with a wrong clock, the new one isn't deleted at once");
    // the oldest one would go if restoring deleted any
    g_Clock = 1798757512;
    SetSave(GetFiles(10));
    const BackupPlace oldest = GetPlace(GetBackups().size() - 1);
    Check(RunTask({ .Type = Task_Restore, .Place = oldest }).Result == Outcome_Done && g_Saves[0].Now == GetFiles(9) && Backups_Find(g_Library, oldest) != nullptr, "the oldest one can be restored when there are too many");
    RunTask({ .Type = Task_Delete, .Place = oldest });
    Check(Backups_Find(g_Library, oldest) == nullptr && AreBackupsComplete(), "and deleted");
}

static void TestRestore()
{
    Reset();
    Restart();
    AddSave(Rally, 1, GetFiles(1));
    MakeNow(Rally);
    const BackupPlace place = GetPlace(0);
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Same && g_Saves[0].Commits == 0, "a save that is the same isn't written");
    SetSave(GetOtherFiles(1));
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Done && g_Saves[0].Committed == GetFiles(1), "a save is replaced");
    Check(GetBackups().size() == 2 && GetBackups()[0].Made == Reason_Restoring && GetBackupFiles(GetPlace(0)) == GetOtherFiles(1), "and backed up before");
    Check(g_Manager.Last.OldSave == GetBackups()[0].Name && g_LastLog == "Pepper Rally, restoring " + place.Name + ": done, the save from before is in " + GetBackups()[0].Name, "it says where");
    const BackupPlace other = GetPlace(0);
    Check(RunTask({ .Type = Task_Restore, .Place = other }).Result == Outcome_Done && GetBackups().size() == 2 && g_Manager.Last.OldSave == place.Name, "also if there was a backup of it");
    RunTask({ .Type = Task_Restore, .Place = place });
    Check(!HasMarker() && IsClean() && AreBackupsComplete(), "nothing is left");

    SetSave(GetOtherFiles(2));
    g_Saves[0].Journal = 0x10000;
    g_Saves[0].Commits = 0;
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Done && g_Saves[0].Committed == GetFiles(1) && g_Saves[0].Commits > 1, "more than fits into the journal");
    SetSave(GetOtherFiles(3));
    g_Saves[0].Space = 0x8000;
    g_Saves[0].Journal = 0x4000;
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Done && g_Saves[0].Space == 0x100000 && g_Saves[0].Journal == 0x40000, "a smaller save gets as much space as it had");
    SetSave(GetOtherFiles(5));
    g_InUse = 3;
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Done, "it can be in use for a moment");
    SetSave(GetOtherFiles(6));
    g_UnknownTimes = 3;
    g_Ns += 1000000000;
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Done, "or it isn't known what runs");
    SetSave(GetOtherFiles(7));
    g_Program = ~0ul;
    g_Ns += 1000000000;
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Failed && g_Saves[0].Committed == GetOtherFiles(7), "but not for longer");
    g_Program = 0;

    const Tree sd = g_Sd.Now, save = g_Saves[0].Committed = g_Saves[0].Now = GetOtherFiles(4);
    const auto is_refused = [&](const std::string& path, std::optional<std::string> data)
    {
        g_Sd.Now = sd;
        g_Sd.Now.erase(GetFolder(place) + path);
        if (data)
            g_Sd.Now[GetFolder(place) + path] = data;
        return RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Changed && g_Saves[0].Committed == save && !HasMarker();
    };
    Check(is_refused("/files/system.bin", std::nullopt), "a backup with a missing file isn't restored");
    Check(is_refused("/files/system.bin", MakeData(100, 9)), "or with a changed one");
    Check(is_refused("/files/slot0/more", ""), "or with one more");
    g_Sd.Now = sd;
    std::erase_if(g_Sd.Now, [&](const auto& entry) { return IsBelow(entry.first, GetFolder(place) + "/files"); });
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Changed && g_Saves[0].Committed == save, "or without any");
    g_Sd.Now = sd;
    g_Sd.Now[GetFolder(place) + "/files/system.bin"] = "edited";
    std::string& info = *g_Sd.Now[GetFolder(place) + "/info.ini"];
    const size_t hash = info.find("hash = ");
    info.erase(hash, info.find('\n', hash) + 1 - hash);
    SetSave(GetFiles(1)); // like the backup was before
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Done && *g_Saves[0].Committed["/system.bin"] == "edited", "without the hash, it can be edited");
    Check(HasBackupOf(GetFiles(1)), "and the save is backed up, although a backup of it was there");
    RunTask({ .Type = Task_Edit, .Place = place, .IsKept = true });
    const std::string changed = *g_Sd.Now[GetFolder(place) + "/info.ini"];
    Check(changed.find("hash") == std::string::npos && changed.find("keep = 1") != std::string::npos, "changing it in the menu keeps what was edited");

    SetSave(save);
    g_LosesWrites = true;
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Incomplete && HasMarker() && g_HasMessage, "it notices if the save isn't what was written");
    g_LosesWrites = false;
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Done && !HasMarker(), "and can be tried again");
    SetSave(save);
    g_Saves[0].Space = 0x8000;
    g_IsStorageFull = true;
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Failed && g_Saves[0].Committed == save && !HasMarker(), "if the console's storage is full, it doesn't say that the sd card is");
    g_IsStorageFull = false;
    g_Saves[0].Journal = 0x80000;
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Done && g_Saves[0].Journal == 0x80000, "a larger journal stays");

    SetSave(GetFiles(11));
    g_LosesCardWrites = true;
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Failed && g_Saves[0].Committed == GetFiles(11) && !HasMarker(), "nothing is replaced if the sd card lost its backup");
    g_LosesCardWrites = false;

    g_Program = Rally;
    SetSave(save);
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Stopped && g_Saves[0].Committed == save && !g_HasMisusedSave, "not while the game runs");
    g_Program = 0;
    g_Saves.clear();
    Run();
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_NoSave, "a save that was deleted can't be replaced");
}

// something happens at each step of a restore. returns how many steps there were
template<typename F> static int RestoreAtEachStep(int at_step, s64 journal, F&& check, bool* out_ok)
{
    int step = 0;
    for (bool is_done = false; !is_done; step++)
    {
        Reset();
        Restart();
        AddSave(Rally, 1, GetFiles(1)).Journal = journal;
        MakeNow(Rally);
        const BackupPlace place = GetPlace(0);
        SetSave(GetOtherFiles(2));
        g_AtStep = (decltype(g_AtStep))at_step;
        g_StartedAtStep = Rally;
        g_StepsLeft = step;
        Outcome outcome = Outcome_Failed;
        bool is_cut = false;
        try
        {
            outcome = Run({ .Type = Task_Restore, .Place = place }).Result;
        }
        catch (PowerCut&)
        {
            is_cut = true;
        }
        is_done = g_StepsLeft >= 0;
        g_StepsLeft = -1;
        const bool ok = check(outcome, is_cut);
        if (!ok)
            printf("     at step %d: outcome %d, %s\n", step, outcome, g_LastLog.c_str());
        *out_ok = *out_ok && ok;
    }
    return step;
}

static void TestInterruptions()
{
    for (const s64 journal : { 0x10000, 0x100000 })
    {
        const bool is_small = journal == 0x10000;
        bool ok = true, was_partial = false;
        int steps = RestoreAtEachStep(AtStep_PowerCut, journal, [&](Outcome, bool is_cut)
        {
            if (!is_cut)
                return g_Saves[0].Committed == GetFiles(1);
            Restart();
            const bool is_whole = g_Saves[0].Committed == GetFiles(1) || g_Saves[0].Committed == GetOtherFiles(2);
            was_partial |= !is_whole;
            Run();
            // nothing is written without asking, but the user is told
            if (HasMarker() ? !g_HasMessage || g_Message.Result != Outcome_Incomplete : !is_whole)
                return false;
            if (!HasBackupOf(GetOtherFiles(2)) && g_Saves[0].Committed != GetOtherFiles(2))
                return false;
            RunTask({ .Type = Task_Restore, .Place = FindBackupOf(GetFiles(1)) });
            return g_Saves[0].Committed == GetFiles(1) && HasBackupOf(GetOtherFiles(2)) && !HasMarker() && AreBackupsComplete();
        }, &ok);
        printf("     %d steps\n", steps);
        Check(ok, is_small ? "the power goes out at any step of a large restore, and it can be done again" : "the same with a small one");
        Check(was_partial == is_small, is_small ? "a large one can be left half done" : "a small one can't");

        for (const int at_step : { AtStep_Error, AtStep_CardFull })
        {
            ok = true;
            bool was_half = false;
            int stale = 0; // it couldn't be removed
            RestoreAtEachStep(at_step, journal, [&](Outcome outcome, bool)
            {
                was_half |= g_Saves[0].Committed != GetFiles(1) && g_Saves[0].Committed != GetOtherFiles(2);
                const bool is_right = outcome == Outcome_Done ? g_Saves[0].Committed == GetFiles(1) : outcome == Outcome_Incomplete ? HasMarker() : g_Saves[0].Committed == GetOtherFiles(2);
                stale += outcome != Outcome_Incomplete && HasMarker();
                const bool can_go_back = g_Saves[0].Committed == GetOtherFiles(2) || HasBackupOf(GetOtherFiles(2));
                if (!is_right || !can_go_back || !IsClean() || g_HasUnmarkedCommit)
                    return false;
                Restart();
                Run();
                RunTask({ .Type = Task_Restore, .Place = FindBackupOf(GetFiles(1)) });
                return AreBackupsComplete() && g_Saves[0].Committed == GetFiles(1) && !HasMarker();
            }, &ok);
            Check(ok && stale <= 2, at_step == AtStep_Error ? "if anything fails, the save is as it was, or it says that it's incomplete" : "the same if the sd card is full");
            Check(was_half == is_small, "and only a large one can be");
        }

        ok = true;
        int stops = 0, late = 0, unnoticed = 0;
        steps = RestoreAtEachStep(AtStep_GameStarts, journal, [&](Outcome outcome, bool)
        {
            stops += outcome == Outcome_Stopped;
            late += outcome == Outcome_Done && g_Program != 0;
            unnoticed += outcome == Outcome_Done && g_Program != 0 && !g_WasCommittedAtStep;
            const bool is_right = outcome == Outcome_Done ? g_Saves[0].Committed == GetFiles(1) : outcome == Outcome_Stopped && g_Saves[0].Committed == GetOtherFiles(2);
            return is_right && !HasMarker() && !g_HasMisusedSave && IsClean() && AreBackupsComplete();
        }, &ok);
        printf("     stopped at %d of %d steps, and finished at %d\n", stops, steps, late);
        // it can't be noticed during the first commit, or right before a large file goes on
        Check(ok && stops > 10 && unnoticed <= (is_small ? 3 : 1) && (late > 5 || !is_small), "if the game starts, it's all or nothing");
    }

    // the same for making one
    for (const int at_step : { AtStep_PowerCut, AtStep_Error, AtStep_GameStarts })
    {
        bool ok = true;
        for (int step = 0, is_done = false; !is_done; step++)
        {
            Reset();
            Restart();
            AddSave(Rally, 1, GetFiles(1));
            MakeNow(Rally);
            SetSave(GetFiles(2));
            g_WantedSettings.Count = 1; // so that it deletes one too
            g_Clock += 60;
            g_AtStep = (decltype(g_AtStep))at_step;
            g_StartedAtStep = Rally;
            g_StepsLeft = step;
            try
            {
                Run({ .Type = Task_Make, .Id = Rally });
            }
            catch (PowerCut&)
            {
            }
            is_done = g_StepsLeft >= 0;
            g_Program = 0;
            Restart();
            Run();
            ok = ok && g_Saves[0].Committed == GetFiles(2) && !GetBackups().empty() && AreBackupsComplete();
        }
        Check(ok, at_step == AtStep_PowerCut ? "the power goes out while one is made" : at_step == AtStep_Error ? "something fails while one is made" : "the game starts while one is made");
    }
}

static void TestUnfinished()
{
    const auto leave_half = []
    {
        Reset();
        Restart();
        AddSave(Rally, 1, GetFiles(1)).Journal = 0x10000;
        MakeNow(Rally);
        SetSave(GetOtherFiles(2));
        g_AtStep = AtStep_PowerCut;
        for (int step = 0; g_Saves[0].Commits == 0; step++)
            try
            {
                g_StepsLeft = step;
                Run({ .Type = Task_Restore, .Place = GetPlace(GetBackups().size() - 1) });
            }
            catch (PowerCut&)
            {
                Reboot();
            }
        g_StepsLeft = -1;
        Restart();
    };
    leave_half();
    const Tree half = g_Saves[0].Committed;
    Check(HasMarker() && half != GetFiles(1) && half != GetOtherFiles(2), "a restore was cut off");
    Run();
    Check(g_Saves[0].Committed == half && g_HasMessage && g_Message.Game == "Pepper Rally" && g_Library[0].Saves[0].IsIncomplete, "it isn't finished without asking, but the user is told");
    const size_t count = GetBackups().size();
    Check(MakeNow(Rally) == Outcome_Incomplete && GetBackups().size() == count, "it isn't backed up like others");
    Check(RunTask({ .Type = Task_MakeAll }).Failed == 1 && GetBackups().size() == count, "also not with all");
    const BackupPlace place = FindBackupOf(GetFiles(1));
    std::string& data = *g_Sd.Now[GetFolder(place) + "/files/system.bin"];
    const std::string before = std::exchange(data, "damaged");
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Changed && HasMarker(), "it says why it can't be restored now");
    data = before;
    g_Clock += 60;
    Check(RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Done && g_Saves[0].Committed == GetFiles(1) && !HasMarker(), "it can be done again");
    Check(GetBackups()[0].Made == Reason_Incomplete && GetBackupFiles(GetPlace(0)) == half && g_Manager.Last.OldSave.empty(), "what was there can be told from the old save");
    Restart();
    Run();
    Check(GetBackups()[0].Made == Reason_Incomplete, "also after a restart");

    for (const bool backs_up : { true, false })
    {
        leave_half();
        g_WantedSettings.BacksUp = backs_up;
        Run();
        const size_t old_count = GetBackups().size();
        g_HasMessage = false;
        PlayAndSave(Rally, g_Saves[0].Committed);
        Check(HasMarker() && GetBackups().size() == old_count, "if the game was started but didn't save, it's still incomplete, and not backed up");
        Check(g_HasMessage == backs_up && (!backs_up || (g_Message.Type == Task_Closed && g_Message.Result == Outcome_Incomplete)), "the user is told again");
        PlayAndSave(Rally, GetFiles(3));
        Check(!HasMarker() && !g_Manager.Games[0].Saves[0].IsIncomplete, "once it has saved, it isn't");
        Check(GetBackups().size() == old_count + backs_up && (!backs_up || (GetBackups()[0].Made == Reason_Closed && GetBackupFiles(GetPlace(0)) == GetFiles(3))), "and is backed up like others");
    }
    g_WantedSettings = {};
    // its switch 2 edition has another id
    leave_half();
    Run();
    PlayAndSave(0x0400000000010000, GetFiles(3));
    Check(!HasMarker() && !g_Manager.Games[0].Saves[0].IsIncomplete, "the other edition can save too");

    leave_half();
    AddSave(Rally, 2, GetFiles(1));
    Run();
    const size_t half_count = GetBackups().size();
    PlayAndSave(Rally, GetFiles(4), 1);
    Check(HasMarker() && GetBackups().size() == half_count && GetBackups(Rally, 1).size() == 1, "if another user has played, only their save is backed up");
    Check(g_Message.Type == Task_Closed && g_Message.Result == Outcome_Done, "and the message is about that");

    // the game was started before the plugin could look at the save
    leave_half();
    g_Program = Rally;
    Run();
    Check(HasMarker() && g_HasMessage, "it isn't forgotten if the game runs before the plugin does");
    g_Program = 0;
    Run();
    Check(HasMarker(), "or after that");
    PlayAndSave(Rally, GetFiles(3));
    Check(!HasMarker(), "but when it saves the next time");

    // the console can be turned off without closing the game
    leave_half();
    Run();
    Restart();
    Run();
    Check(HasMarker() && g_HasMessage, "another start doesn't make it complete");
    g_Program = Rally;
    Run();
    SetSave(GetFiles(3));
    Restart();
    g_Program = 0;
    Run();
    Check(!HasMarker() && !g_HasMessage, "if the game has saved before the console was turned off, it's known at the next start");

    // it's cut off again after what was in it is known
    leave_half();
    Run();
    const BackupPlace again = FindBackupOf(GetFiles(1));
    const int commits = g_Saves[0].Commits;
    g_AtStep = AtStep_PowerCut;
    for (int step = 0; g_Saves[0].Commits == commits; step++)
        try
        {
            g_StepsLeft = step;
            Run({ .Type = Task_Restore, .Place = again });
        }
        catch (PowerCut&)
        {
            Reboot();
        }
    g_StepsLeft = -1;
    const bool is_whole = g_Saves[0].Committed == GetFiles(1);
    Restart();
    Run();
    Check(!is_whole && HasMarker() && g_HasMessage, "if restoring it is cut off again, that isn't taken for a change by the game");

    // seedswap replaces the save before it says so
    leave_half();
    Run();
    const Tree half_save = g_Saves[0].Committed;
    SetSave(GetFiles(5));
    Manager_Open();
    Run();
    Check(HasMarker(), "opening the menu while a tool replaces the save doesn't make it complete");
    SetSave(half_save);
    Play(Rally);
    Check(HasMarker(), "it's still incomplete when it's back");
    SetFile("/nx2/.layered", "moss 0100000000010000 0 0100000000010000 0 1\n");
    SetFile("/nx2/moss/direct.txt", "01000000000a0000 1 Moss Harbor\n");
    SetFile("/kaihen/contents/0100000000010000/exefs/main", "code");
    PlayAndSave(Rally, GetFiles(6));
    RemoveFiles("/nx2");
    RemoveFiles("/kaihen");
    Play(Rally);
    Check(HasMarker(), "or if only another game has written into it");
    PlayAndSave(Rally, GetFiles(3));
    Check(!HasMarker(), "until its own game saves");

    leave_half();
    Run();
    g_Saves.clear();
    Play(Rally);
    Check(!HasMarker(), "or if the save was deleted");

    // the game starts while its save is replaced, and then that fails
    Reset();
    Restart();
    AddSave(Rally, 1, GetFiles(1)).Journal = 0x10000;
    MakeNow(Rally);
    SetSave(GetOtherFiles(2));
    const BackupPlace started = GetPlace(0);
    g_Clock += 60;
    g_OnRead = []
    {
        if (g_Saves[0].Commits == 0 || g_Program != 0)
            return;
        g_Program = Rally;
        g_AtStep = AtStep_Error;
        g_StepsLeft = 0;
    };
    const Outcome cut_off = RunTask({ .Type = Task_Restore, .Place = started }).Result;
    g_OnRead = nullptr;
    g_StepsLeft = -1;
    const size_t cut_off_count = GetBackups().size();
    Check(cut_off == Outcome_Incomplete && g_Program == Rally && HasMarker(), "if the game started while its save was replaced, it's incomplete");
    g_Program = 0;
    Run();
    Check(HasMarker() && GetBackups().size() == cut_off_count, "also after it was closed");

    // it fails again, at any step
    bool ok = true;
    int failures = 0;
    for (int step = 0, is_done = false; !is_done; step++)
    {
        leave_half();
        Run();
        // the other one, which is what the save was before
        const BackupPlace old = FindBackupOf(GetOtherFiles(2));
        g_AtStep = AtStep_Error;
        g_StepsLeft = step;
        const Outcome outcome = Run({ .Type = Task_Restore, .Place = old }).Result;
        is_done = g_StepsLeft >= 0;
        g_StepsLeft = -1;
        failures += outcome != Outcome_Done;
        ok = ok && (outcome == Outcome_Done ? g_Saves[0].Committed == GetOtherFiles(2) : HasMarker());
        Restart();
        Run();
        RunTask({ .Type = Task_Restore, .Place = old });
        ok = ok && g_Saves[0].Committed == GetOtherFiles(2) && !HasMarker() && AreBackupsComplete();
    }
    printf("     failed again at %d steps\n", failures);
    Check(ok && failures > 10, "it isn't forgotten if it fails again");

    // so is the save of another game
    leave_half();
    AddSave(Bay, 1, GetFiles(3));
    Run();
    MakeNow(Bay);
    const BackupPlace bay = GetPlace(0, Bay);
    SetSave(GetFiles(4), 1);
    Check(RunTask({ .Type = Task_Restore, .Place = bay }).Result == Outcome_Done && HasMarker(), "restoring another game doesn't forget it");
    g_Program = Bay;
    Run();
    Check(HasMarker(), "or playing that one");
    g_Program = 0;
    Run();
    while (!GetBackups().empty())
        RunTask({ .Type = Task_Delete, .Place = GetPlace(0) });
    Check(!HasMarker(), "it is when all backups are deleted");
    leave_half();
    std::erase_if(g_Sd.Now, [](const auto& entry) { return entry.first.find("/2026-") != std::string::npos; });
    Run();
    Check(!HasMarker(), "also by hand");
}

static void TestStopping()
{
    Reset();
    AddSave(Rally, 1, GetFiles(1));
    FsFileSystem save = { {}, &g_Saves[0] }, *sd = fsdevGetDeviceFileSystem("sdmc");
    int calls = 0;
    const CanGoOn stop_later = [&] { return ++calls < 3; };
    Contents contents;
    Check(Files_ReadContents({ &save, "" }, stop_later, &contents) == FilesStopped && calls == 3, "reading stops right away");
    calls = 0;
    Check(Files_Copy({ &save, "" }, { sd, "/config" }, stop_later, &contents) == FilesStopped && calls == 3 && IsClean(), "and copying");

    MakeNow(Rally);
    const Library before = g_Library;
    int asked = 0;
    Check(!Backups_Read(&g_Library, [&] { return ++asked < 3; }) && g_Library.size() == before.size() && !g_Library.empty(), "and reading the list, which stays as it was");
    g_IsStarted = true;
    Manager_Stop();
    Check(g_HasWaited, "the plugin waits for the thread");
    g_IsStarted = false;
    Restart();
    for (int i = 0; i < 4; i++)
    {
        SetSave(GetFiles(i));
        MakeNow(Rally);
    }
    const size_t count = GetBackups().size();
    g_IsStopping = true;
    Backups_DeleteOld(&g_Library, GetPlace(0), 1, WillKeep);
    Check(count > 2 && GetBackups().size() == count, "old ones aren't deleted anymore when it stops");
    g_IsStopping = false;

    // the plugin stops in the middle of a restore
    for (const s64 journal : { 0x10000, 0x100000 })
    {
        bool ok = true;
        int stops = 0, finished = 0;
        for (int read = 1; read < 40; read++)
        {
            Reset();
            Restart();
            AddSave(Rally, 1, GetFiles(1)).Journal = journal;
            MakeNow(Rally);
            SetSave(GetOtherFiles(2));
            int reads = 0;
            g_OnRead = [&] { if (++reads == read) g_IsStopping = true; };
            const Outcome outcome = Run({ .Type = Task_Restore, .Place = GetPlace(0) }).Result;
            stops += outcome == Outcome_Stopped;
            finished += outcome == Outcome_Done && g_IsStopping;
            ok = ok && !HasMarker() && IsClean() && (outcome == Outcome_Done ? g_Saves[0].Committed == GetFiles(1) : outcome == Outcome_Stopped && g_Saves[0].Committed == GetOtherFiles(2));
        }
        Check(ok && stops > 5 && finished > 0, journal == 0x10000 ? "a restore stops with the plugin, or is finished if it can't go back" : "a small one too");
    }
    Restart();
}

static void TestGames()
{
    Reset();
    Restart();
    AddSave(Rally, 1, GetFiles(1));
    AddSave(UmberfallSave, 1, GetFiles(2));
    AddSave(Bay, 1, GetFiles(3));
    Run();
    Check(g_Library.empty() && !g_HasMessage, "nothing is backed up without a game");
    g_Program = Rally;
    Run();
    g_Ns += 72 * 60 * 1000000000ul;
    Check(g_Manager.Running == Rally && g_Manager.RunningName == "Pepper Rally" && g_Library.empty() && !g_HasMisusedSave, "not while one runs");
    g_Program = 0;
    g_InUse = 3;
    Run();
    Check(GetBackups().size() == 1 && GetBackups()[0].Made == Reason_Closed && GetBackups()[0].Minutes == 72, "but when it's closed, even if the save is still in use for a moment");
    Check(g_LastLog == "Pepper Rally was closed after 72 min, backing up: done", "that's in the log");
    Check(g_HasMessage && g_Message.Game == "Pepper Rally" && g_Message.Result == Outcome_Done, "with a message");

    g_HasMessage = false;
    g_Program = Rally;
    Run();
    g_Program = 0;
    Run();
    Check(GetBackups().size() == 1 && !g_HasMessage, "without one if nothing has changed");
    Check(g_LastLog == "Pepper Rally was closed after 0 min, backing up: nothing has changed", "but the log says so");

    g_Program = Umberfall;
    Run();
    g_Program = Bay;
    Run();
    Check(GetBackups(UmberfallSave).size() == 1 && GetBackups(UmberfallSave)[0].Game == "Tales of Umberfall", "a switch 2 edition can have the save of the other one");
    Restart();
    Run();
    Check(GetBackups(UmberfallSave)[0].Game == "Tales of Umberfall", "a name in two lines doesn't break its file");
    g_Program = ~0ul;
    Run();
    Check(GetBackups(Bay).empty() && g_Manager.Running == Bay, "if it isn't known what runs, it waits");
    g_WantedSettings.SetLeftOut(Bay, true);
    g_Program = 0;
    Run();
    Check(GetBackups(Bay).empty(), "a game can be left out");
    g_WantedSettings = { .BacksUp = false };
    g_Program = Bay;
    Run();
    g_Program = 0;
    Run();
    Check(GetBackups(Bay).empty(), "or all of them");

    g_WantedSettings.SetLeftOut(Bay, true);
    SetSave(GetFiles(4));
    SetSave(GetFiles(5), 1);
    g_Program = Umberfall;
    const Report report = RunTask({ .Type = Task_MakeAll });
    Check(report.Done == 1 && report.Failed == 0 && report.Skipped == 1 && GetBackups().size() == 2 && GetBackups(UmberfallSave).size() == 1 && GetBackups(Bay).empty() && !g_HasMisusedSave,
        "backing up all leaves out those games, and the one that runs");
    g_WantedSettings = {};
    Check(MakeNow(Bay) == Outcome_Done, "but a game that is left out can be backed up alone");
    g_InUse = 1000;
    SetSave(GetFiles(6));
    g_HasMessage = false;
    Manager_Open();
    Check(MakeNow(Rally) == Outcome_InUse && !g_HasMessage, "a save that stays in use isn't backed up");
    Manager_Close();
    g_WantedSettings.ShowsMessages = false;
    Check(MakeNow(Rally) == Outcome_InUse && g_HasMessage, "if the menu was closed since, there's a message");
    g_HasMessage = false;
    g_Program = Rally;
    Run();
    g_InUse = 1000;
    g_Program = 0;
    Run();
    Check(g_HasMessage && g_Message.Result == Outcome_InUse, "also when it was closed, and if other messages are off");
    g_HasMessage = false;
    Check(RunTask({ .Type = Task_MakeAll }).Failed != 0 && g_HasMessage, "and if not all could be backed up");
    g_InUse = 0;
    g_HasMessage = false;
    Check(MakeNow(Rally) == Outcome_Done && !g_HasMessage, "but what worked can be hidden");
    const BackupPlace old = GetPlace(1);
    Check(RunTask({ .Type = Task_Restore, .Place = old }).Result == Outcome_Done && g_HasMessage, "except for restoring");
    g_HasMessage = false;
    Check(RunTask({ .Type = Task_Restore, .Place = old }).Result == Outcome_Same && !g_HasMessage, "if there was something to do");
    g_WantedSettings = {};

    // nx2-imgui is restarting, or too old
    g_CanShow = g_HasMessage = false;
    g_InUse = 1000;
    SetSave(GetFiles(7));
    g_Program = Rally;
    Run();
    g_Program = 0;
    Run();
    g_CanShow = true;
    Run(20);
    Check(g_HasMessage && g_Message.Game == "Pepper Rally" && g_Message.Result == Outcome_InUse, "a message that can't be shown is sent again later");
    g_HasMessage = false;
    Run(20);
    Manager_Open();
    Check(!g_HasMessage && g_Manager.Last.Type == Task_None, "but only until it was shown");
    Manager_Close();
    g_CanShow = false;
    MakeNow(Rally);
    Manager_Open();
    Check(g_Manager.Last.Result == Outcome_InUse && g_Manager.Last.Game == "Pepper Rally", "or the menu says that it failed");
    Manager_Close();
    g_CanShow = true;
    Run(20);
    Check(!g_HasMessage, "and then there's no message");
    g_CanShow = false;
    MakeNow(Rally);
    g_InUse = 0;
    Check(MakeNow(Rally) == Outcome_Done, "the next backup can work");
    Manager_Open();
    Check(g_Manager.Last.Type == Task_None, "so the menu doesn't say that it failed");
    Manager_Close();
    g_CanShow = true;
    Run(20);
    Check(g_HasMessage && g_Message.Result == Outcome_Done, "and the message is about the last one");

    // one of its users has nothing new, and one can't be backed up
    Reset();
    Restart();
    AddSave(Rally, 1, GetFiles(1));
    AddSave(Rally, 2, GetFiles(1));
    MakeNow(Rally);
    SetSave(GetFiles(2));
    Check(MakeNow(Rally) == Outcome_Done, "one of two users has a new save");
    SetSave(GetFiles(3), 1);
    Check(MakeNow(Rally) == Outcome_Done, "or the other one");
    SetSave(GetFiles(4), 0);
    SetSave(GetFiles(4), 1);
    g_AtStep = AtStep_CardFull;
    g_StepsLeft = 4;
    Check(MakeNow(Rally) == Outcome_CardFull && GetBackups(Rally, 1).size() == 3, "what failed is what is shown");
    g_StepsLeft = -1;
    SetSave(GetFiles(5), 0);
    SetSave(GetFiles(5), 1);
    g_StepsLeft = 4;
    Check(RunTask({ .Type = Task_MakeAll }).Result == Outcome_CardFull && GetBackups(Rally, 1).size() == 3, "all others are left out when the sd card is full");
    g_StepsLeft = -1;

    // others start and stop while files are copied
    Reset();
    Restart();
    AddSave(Rally, 1, GetFiles(1));
    AddSave(Bay, 1, GetFiles(2));
    Run();
    int read = 0;
    g_ClosedGames = 0;
    g_OnRead = [&]
    {
        g_Ns += 1000000000;
        read++;
        g_Program = read < 4 ? Bay : 0;
    };
    RunTask({ .Type = Task_Make, .Id = Rally });
    g_OnRead = nullptr;
    g_Program = 0;
    Run();
    Check(GetBackups().size() == 1 && GetBackups(Bay).size() == 1 && GetBackups(Bay)[0].Made == Reason_Closed && read > 4 && g_ClosedGames == 1, "a game is noticed that ran while another one was backed up");

    // the menu deletes two before the first one is gone
    SetSave(GetFiles(6));
    MakeNow(Rally);
    const BackupPlace first = GetPlace(0), second = GetPlace(1);
    Manager_Delete(first);
    Manager_Delete(second);
    RunOnce();
    Check(Backups_Find(g_Library, second) != nullptr && Backups_Find(g_Manager.Games, second) == nullptr, "the second one doesn't come back in the menu");
    RunOnce();
    Check(Backups_Find(g_Library, second) == nullptr && AreBackupsComplete(), "and is deleted too");

    // it isn't known what runs, for a moment or longer
    for (const int times : { 3, 1000 })
    {
        SetSave(GetFiles(times));
        g_Program = Rally;
        Run();
        g_Program = 0;
        g_Clock += 60;
        g_HasMessage = false;
        bool is_first = true;
        g_OnRead = [&] { g_UnknownTimes = std::exchange(is_first, false) ? times : g_UnknownTimes; };
        Run(2);
        g_OnRead = nullptr;
        g_UnknownTimes = 0;
        Check(!is_first && g_HasMessage && g_Manager.Last.Result == (times == 3 ? Outcome_Done : Outcome_Failed), times == 3 ? "it's tried again if it isn't known what runs" : "and the user is told if it stays like that");
    }
}

static void TestSettings()
{
    Settings settings;
    Check(Settings_Parse("", settings).empty() && settings == Settings(), "no settings are the default ones");
    settings = { .BacksUp = false, .Count = 0, .ShowsMessages = false, .LeftOut = { Rally, UmberfallSave } };
    Settings read;
    Check(Settings_Parse(Settings_Format(settings).c_str(), read).empty() && read == settings, "settings are the same after saving them");
    Check(read.IsLeftOut(Umberfall) && !read.IsLeftOut(Bay), "a game is left out in both editions");
    read.SetLeftOut(Umberfall, false);
    Check(read.LeftOut == std::vector<u64>{ Rally }, "and put back");
    Check(Settings_Parse("count = 1000", read) == "count" && Settings_Parse("leave_out = game", read) == "leave_out" && Settings_Parse("on_close = 2", read) == "on_close", "wrong ones are found");
}

// ---- games in the place of another title

static constexpr u64 Hidden = 0x01000000000A0000; // isn't installed
static const std::string Contents_ = "/kaihen/contents/", SwapData = "/switch/seedswap/", SwapSettings = "/config/seedswap/config.ini";

// seedswap writes the bytes in the order that they have in memory
static std::string GetSwapUser(size_t save)
{
    std::string text;
    for (size_t i = 0; i < sizeof(AccountUid); i++)
    {
        char hex[3];
        snprintf(hex, sizeof(hex), "%02x", ((const u8*)&g_Saves[save].Info.uid)[i]);
        text += hex;
    }
    return text;
}

static void PutSwapGame(const std::string& folder)
{
    SetFile(Contents_ + folder + "/exefs.nsp", "code");
    SetFile(Contents_ + folder + "/romfs.bin", "files");
}

// a game in the place of rally, for its first user
static void SetSwap(const std::string& game, const std::string& info)
{
    SetFile(SwapSettings, "play_user=" + GetSwapUser(0) + "\n");
    SetFile(SwapData + "state.ini", "active=\nactive.0100000000010000=" + game + "\nhost=0100000000010000\nby=SeedSwap\n");
    SetFile(SwapData + "games/" + game + "/game.ini", info);
    PutSwapGame("0100000000010000");
}
static void RemoveTools()
{
    for (const char* folder : { "/kaihen", "/switch/seedswap", "/seedswap", "/config/seedswap", "/nx2", "/nx2-relink", "/nx2-flow" })
        RemoveFiles(folder);
}

static Owner FindOwner(u64 title = Rally, size_t save = 0)
{
    return Owners(fsdevGetDeviceFileSystem("sdmc")).Find(title, g_Saves[save].Info.save_data_type == FsSaveDataType_Account ? &g_Saves[save].Info.uid : nullptr, 0);
}
// it stays in the title, but this game can write into it
static bool IsReplaced(const std::string& game, u64 title = Rally, size_t save = 0) { return FindOwner(title, save) == Owner{ .Replaced = game }; }
static bool IsItself(u64 title = Rally, size_t save = 0) { return FindOwner(title, save) == Owner(); }
static bool IsUnknown(u64 title = Rally, size_t save = 0) { return !FindOwner(title, save).IsKnown; }

static void TestSeedSwap()
{
    Reset();
    AddSave(Rally, 1, {});
    AddSave(Rally, 2, {});
    AddSave(Bay, 1, {});
    AddSave(Rally, 0, {}, FsSaveDataType_Device);
    Check(IsItself() && IsItself(Bay, 2) && IsItself(Rally, 3), "without a tool, a save is from its title");

    SetSwap("01000000000a0000", "id=x\nname=Moss Harbor\ntitle_id=01000000000A0000\n");
    const Owner hidden = FindOwner();
    Check(hidden == Owner{ .Id = Hidden, .Slot = "seedswap-01000000000a0000", .Name = "Moss Harbor", .Tool = "SeedSwap" }, "seedswap has put another game in a title");
    Check(IsReplaced("Moss Harbor", Rally, 1) && IsReplaced("Moss Harbor", Rally, 3), "other users can start it too, and it writes into their saves, or the one of all users");
    Check(IsItself(Bay, 2), "but not in other titles");
    SetSwap("01000000000a0000-2", "name=Moss Harbor\ntitle_id=01000000000a0000\n");
    Check(FindOwner().Id == Hidden && FindOwner().Slot != hidden.Slot, "a second copy of it has another save");
    SetSwap("kept-1", "name=\n");
    const Owner kept = FindOwner();
    SetSwap("kept-2", "name=\n");
    Check(kept.IsKnown && kept.Name == "kept-1" && kept.Id != 0 && FindOwner().Id != kept.Id && !IsSameGame(kept.Id, Rally), "games without a title id aren't the same");
    SetSwap("04000000000a0000", "");
    Check(IsSameGame(FindOwner().Id, Hidden), "a switch 2 edition is the same game");
    SetSwap("0100000000010000", "title_id=0100000000010000\n");
    Check(IsItself(), "a game in its own title isn't swapped");
    SetFile(SwapSettings, "play_user=\n");
    Check(IsItself() && IsItself(Rally, 3), "also if no user was chosen for that");

    for (const char* file : { "romfs.bin", "exefs.nsp" })
    {
        SetSwap("01000000000a0000", "");
        RemoveFiles(Contents_ + "0100000000010000/" + file);
        Check(IsUnknown() && IsUnknown(Rally, 1) && IsUnknown(Rally, 3), "with only one file of the game, something was cut off");
    }
    SetSwap("host-0100000000010000", "");
    RemoveFiles(Contents_ + "0100000000010000/exefs.nsp");
    Check(IsItself(), "but the title can have mods with such a file");
    SetSwap("01000000000a0000", "");
    RemoveFiles(Contents_ + "0100000000010000");
    SetFile(Contents_ + "0100000000010000/romfs/a", "mod");
    Check(IsItself(), "without the files of the game, it's the title again");
    RemoveFiles(Contents_ + "0100000000010000");
    PutSwapGame("0400000000010000");
    Check(FindOwner().Id == Hidden, "they can be in the folder of the switch 2 edition");
    for (const char* game : { "", "host-0100000000010000", "../x" })
    {
        SetFile(SwapData + "state.ini", std::string("active.0100000000010000=") + game + "\n");
        Check(IsUnknown() && IsUnknown(Rally, 1), "files of a game that seedswap doesn't name");
    }
    SetSwap("01000000000a0000", "");
    SetFile(SwapSettings, "play_user=\n");
    Check(IsUnknown(), "or it isn't known for which user");
    SetSwap("01000000000a0000", "");
    SetFile(SwapData + "journal.ini", "from=\nto=01000000000a0000\n");
    Check(IsUnknown() && IsUnknown(Rally, 1) && IsItself(Bay, 2), "a switch that was cut off");
    SetFile(SwapData + "state.ini", "active=\nhost=0100000000010000\n");
    Check(IsUnknown() && IsItself(Bay, 2), "also the first one in a title");
    RemoveFiles(SwapData + "state.ini");
    Check(IsUnknown() && IsItself(Bay, 2), "or if it isn't known where");
    RemoveTools();

    // it writes files as .new first, and can be cut off before it renames them
    const auto leave_new = [](const std::string& path) { g_Sd.Now[path + ".new"] = g_Sd.Now[path]; g_Sd.Now.erase(path); };
    for (const std::string& file : { SwapData + "state.ini", SwapSettings, SwapData + "games/kept-1/game.ini" })
    {
        SetSwap("kept-1", "name=Moss Harbor\ntitle_id=01000000000a0000\n");
        leave_new(file);
        Check(FindOwner().Id == Hidden && FindOwner().Name == "Moss Harbor", "a file that wasn't renamed yet is read");
        RemoveTools();
    }
    SetSwap("01000000000a0000", "");
    SetFile(SwapData + "journal.ini.new", "from=\nto=x\n");
    Check(IsUnknown() && IsItself(Bay, 2), "also about a switch");
    RemoveTools();

    SetSwap("01000000000a0000", "");
    SetFile("/seedswap/state.ini", "active.0100000000030000=01000000000a0000\n");
    PutSwapGame("0100000000030000");
    Check(FindOwner().Id == Hidden && IsItself(Bay, 2), "the old folder isn't used if the new one is there");
    RemoveFiles("/config/seedswap");
    SetFile("/seedswap/config.ini", "play_user=" + GetSwapUser(2) + "\n");
    Check(IsItself() && FindOwner(Bay, 2).Id == Hidden, "or else it is");
}

static void SetLayered(const std::string& text, bool is_kept = false, const std::string& root = "/nx2")
{
    RemoveTools();
    SetFile(root + "/.layered", text);
    SetFile(Contents_ + "0100000000010000/exefs/main", "code");
    if (is_kept)
        SetFile(Contents_ + "0100000000010000.kept/romfs/a", "mod");
}

static void SetFlow(int saves, const std::string& title, const std::string& slot, const std::string& end = "mods\t\npatches\t\nromfs_dir\t0\n")
{
    RemoveTools();
    SetFile("/nx2-flow/.layered", "nx2-flow layered 1\nhome\tsdmc:/nx2/moss\nfolder\t0100000000010000\nkept\t0\ndonor\t" + title + "\nsaves\t" + std::to_string(saves) + "\nslot\t" + slot + "\n" + end);
    SetFile("/nx2/moss/direct.txt", "01000000000a0000 1 Moss Harbor\n");
    SetFile(Contents_ + "0100000000010000/exefs/main", "code");
}

static void TestNx2()
{
    Reset();
    AddSave(Rally, 1, {});
    AddSave(Rally, 2, {});
    AddSave(Bay, 1, {});
    AddSave(Rally, 0, {}, FsSaveDataType_Device);
    const std::string direct = "/nx2/moss/direct.txt", title = "01000000000a0000 1 Moss Harbor\nsave 1 2\n";
    SetLayered("moss 0100000000010000 0 0100000000010000 1 1\n");
    SetFile(direct, title);
    const Owner first = FindOwner();
    Check(first == Owner{ .Id = Hidden, .Slot = "nx2-moss-save-lfs", .Name = "Moss Harbor", .Tool = "nx2-layered" } && FindOwner(Rally, 1) == first && IsItself(Bay, 2), "nx2-layered swaps the saves of all users");
    SetLayered("moss 0100000000010000 0 0100000000010000 1 3\n");
    Check(FindOwner().Slot == "nx2-moss-save-lfs-3" && FindOwner().Tool == "nx2-layered, slot 3" && FindOwner().Name == "moss" && FindOwner().Id != Hidden, "in slots, and maybe without a title id");
    SetLayered("moss 0400000000010000 0 0100000000010000 1 1\n");
    Check(IsUnknown(), "without its files, the save is being put back");
    SetFile(Contents_ + "0400000000010000/exefs/main", "code");
    Check(FindOwner().IsKnown && !IsItself(), "they can be in the folder of the switch 2 edition");
    SetLayered("moss 0100000000010000 1 0100000000010000 1 1\n");
    Check(IsUnknown(), "or if what was there before is back already");
    SetLayered("moss 0100000000010000 1 0100000000010000 1 1\n", true);
    Check(FindOwner().IsKnown && !IsItself(), "it isn't yet");
    SetLayered("moss 0100000000010000 0 0100000000010000 0 1 1\n");
    Check(IsItself(), "the game can also save to the sd card");
    SetLayered("moss 0100000000010000 0 0100000000010000 0 1\n");
    SetFile(direct, title);
    Check(IsReplaced("Moss Harbor") && IsReplaced("Moss Harbor", Rally, 1) && IsItself(Bay, 2), "or use the saves of the title, if they weren't swapped");
    SetFile(direct, "0100000000010000 1 Pepper Rally\n");
    Check(IsItself(), "which are its own in its own place");
    SetLayered("moss 0100000000010000 0 0100000000010000 0 1\n");
    SetFile(direct, title);
    RemoveFiles(Contents_ + "0100000000010000");
    const bool is_itself = IsItself() && IsItself(Rally, 3);
    SetFile(Contents_ + "0100000000010000/romfs/a", "mod");
    Check(is_itself && IsItself(), "once the game's files were deleted, nothing writes into them, also before the tool knows");
    SetLayered("moss 0100000000010000 0 0100000000010000 1 2\n");
    SetFile(direct, "0100000000010000 1 Pepper Rally\n");
    Check(FindOwner().Slot == "nx2-moss-save-lfs-2" && IsItself(Rally, 3), "a game with another save in its own place still has the one of all users");
    SetFile(direct, title);
    Check(IsReplaced("Moss Harbor", Rally, 3), "but another game writes into that");
    SetLayered("moss 0100000000010000 0\n");
    Check(IsUnknown() && IsItself(Bay, 2), "a swap that was cut off");
    SetFile(direct, title);
    Check(IsUnknown(), "also if the game is known");
    SetFile(direct, "0100000000010000 1 Pepper Rally\n");
    Check(IsItself(), "but in its own place, it isn't swapped");
    SetFile("/nx2/moss/donor.cfg", "slot=2\nselfsave=0\n");
    Check(IsItself(), "that's the setting for it");
    SetFile("/nx2/moss/donor.cfg", "slot=2\nselfsave=2\n");
    Check(IsUnknown(), "if it has another save there too, it's being swapped");
    SetLayered("moss 0100000000010000 0 0100000000010000 1 1\n");
    RemoveFiles(Contents_ + "0100000000010000");
    SetFile(Contents_ + "0100000000010000/mods/a", "mod");
    Check(IsUnknown(), "the folder can stay when the save is put back, with other files in it");
    for (const char* text : { "", "moss", "moss 0100000000010000 0 0100000000010000" })
    {
        SetLayered(text);
        Check(IsUnknown() && IsItself(Bay, 2), "a file that is only half there");
    }
    SetLayered("moss 0100000000010000 0 0100000000010000 1 1\n", false, "/nx2-relink");
    Check(FindOwner().Slot == "nx2-relink-moss-save-lfs", "an earlier version had another folder");

    SetFlow(1, "0100000000010000", "sdmc:/nx2/moss/save-lfs");
    Check(FindOwner().Id == first.Id && FindOwner().Slot == first.Slot && FindOwner().Tool == "nx2-flow", "nx2-flow can swap the same save");
    SetFlow(0, "0100000000010000", "sdmc:/nx2/moss/save-lfs");
    Check(IsReplaced("Moss Harbor") && IsReplaced("Moss Harbor", Rally, 1), "it doesn't say if the game uses the save of the title, or has its own on the sd card");
    RemoveFiles(Contents_ + "0100000000010000");
    SetFile(Contents_ + "0100000000010000/exefs.nsp", "code");
    Check(IsReplaced("Moss Harbor"), "its code can also be in one file");
    RemoveFiles(Contents_ + "0100000000010000");
    Check(IsItself(), "that doesn't matter once its files were deleted");
    SetFlow(0, "0000000000000000", "sdmc:/nx2/moss/save-lfs");
    Check(IsUnknown() && IsItself(Bay, 2), "a swap that was cut off there");
    SetFlow(0, "0000000000000000", "");
    Check(IsItself(), "but not if it only has mods");
    SetFile("/nx2/moss/game.cfg", "selfsave=second\n");
    Check(IsUnknown(), "or if the installed game gets another save");

    // its own games
    SetFlow(1, "0100000000010000", "sdmc:/nx2/moss/save-lfs");
    RemoveFiles("/nx2/moss/direct.txt");
    SetFile("/nx2/moss/info.txt", "# unpacked\ntitle_id=04000000000a0000\nkind=1\ntitle=Moss Harbor\n");
    Check(FindOwner().Id == Hidden && FindOwner().Name == "Moss Harbor", "a game that nx2-flow unpacked is known too");
    SetFlow(0, "0000000000000000", "sdmc:/nx2/moss/save-lfs");
    RemoveFiles("/nx2/moss/direct.txt");
    SetFile("/nx2/moss/info.txt", "title_id=0100000000010000\ntitle=Pepper Rally\n");
    Check(IsItself(), "and has its own save in its own place");
    SetFile("/nx2-flow/0100000000010000/game.cfg", "selfsave=second\n");
    Check(IsUnknown(), "or another one, while that is swapped");
    SetFlow(1, "0100000000010000", "sdmc:/nx2/moss/save-lfs", "");
    Check(IsUnknown(), "a file of it that is only half there");
    SetFlow(1, "0100000000010000", "sdmc:/nx2/moss/save-lfs");
    SetFile("/nx2/.layered", "moss 0100000000010000 0 0100000000010000 1 1\n");
    Check(IsUnknown(), "both can't have the same title");

    // it puts the files of seedswap aside
    SetFlow(1, "0100000000010000", "sdmc:/nx2/moss/save-lfs");
    SetFile("/nx2-flow/.layered", std::string(*g_Sd.Now["/nx2-flow/.layered"]).replace(g_Sd.Now["/nx2-flow/.layered"]->find("kept\t0"), 6, "kept\t1"));
    SetSwap("kept-1", "name=Other\n");
    PutSwapGame("0100000000010000.kept");
    Check(FindOwner().Tool == "nx2-flow", "a game over one of seedswap");
    SetFile("/nx2-flow/.layered", "home\tsdmc:/nx2/moss\nfolder\t0100000000010000\nkept\t1\ndonor\t0100000000010000\nsaves\t0\nslot\tx\nromfs_dir\t0\n");
    SetFile("/nx2/moss/direct.txt", title);
    Check(IsReplaced("Moss Harbor"), "and can use its save, if that wasn't swapped");

    // or seedswap has put its game over it
    for (const int swapped : { 0, 1 })
    {
        SetLayered("moss 0100000000010000 0 0100000000010000 " + std::to_string(swapped) + " 1\n");
        SetFile(direct, title);
        SetSwap("kept-1", "name=Other\n");
        g_Sd.Now[Contents_ + "0100000000010000/exefs.host"] = std::nullopt;
        Check(swapped ? IsUnknown() : FindOwner().Name == "Other", swapped ? "over one with a swapped save, it isn't clear" : "over one without a swapped save, it's that game");
    }
    SetLayered("moss 0100000000010000 1 0100000000010000 0 1 1\n", true);
    SetSwap("kept-1", "name=Other\n");
    RemoveFiles(Contents_ + "0100000000010000");
    SetFile(Contents_ + "0100000000010000/exefs/main", "code");
    PutSwapGame("0100000000010000.kept");
    Check(FindOwner().Name == "Other", "a game that saves to the sd card leaves the save of the other one there");
}

static size_t CountBackups(u64 id, const std::string& end)
{
    for (const GameBackups& game : g_Library)
        for (const SaveBackups& save : game.Saves)
            if (game.Id == id && (end.empty() ? GetUserKey(save.Key) == save.Key : save.Key.ends_with(end)))
                return save.Backups.size();
    return 0;
}
static BackupPlace GetNewest(u64 id, const std::string& end)
{
    for (const GameBackups& game : g_Library)
        for (const SaveBackups& save : game.Saves)
            if (game.Id == id && !save.Backups.empty() && (end.empty() ? GetUserKey(save.Key) == save.Key : save.Key.ends_with(end)))
                return { id, save.Key, save.Backups[0].Name };
    return {};
}
// seedswap only swaps the save of one user, but another one starts the game too
static void TestOtherUsers()
{
    Reset();
    Restart();
    AddSave(Rally, 1, GetFiles(1));
    AddSave(Rally, 2, GetFiles(2));
    AddSave(Rally, 0, GetFiles(3), FsSaveDataType_Device);
    Play(Rally);
    const std::string user = "00000000000000020000000000000005", shared = "shared";
    const BackupPlace own = { Rally, user, FindSave(Rally, user)->Backups[0].Name };
    SetSwap("01000000000a0000", "name=Moss Harbor\ntitle_id=01000000000a0000\n");
    g_WantedSettings.Count = 2;
    g_HasMessage = false;
    for (int i = 0; i < 4; i++)
    {
        SetSave(GetFiles(10 + i), 1);
        SetSave(GetFiles(20 + i), 2);
        Play(Rally);
    }
    Check(FindSave(Rally, user)->Backups.size() == 1 && GetBackupFiles(own) == GetFiles(2) && FindSave(Rally, shared)->Backups.size() == 1, "what the other game wrote isn't a backup of the title, and pushes none out");
    Check(g_Message.Id == Hidden, "only the swapped save is backed up");
    SetSave(GetFiles(30));
    g_HasMessage = false;
    g_WantedSettings.SetLeftOut(Hidden, true);
    Play(Rally);
    Check(!g_HasMessage && g_LastLog == "Pepper Rally was closed, but another game is in its place, so its saves aren't backed up", "without any, the log says why");
    g_WantedSettings = {};
    Check(MakeNow(Rally) == Outcome_Replaced && FindSave(Rally, user)->Backups.size() == 1, "also not if the user asks");
    RunTask({ .Type = Task_MakeAll });
    Check(FindSave(Rally, user)->Backups.size() == 1, "or with all");
    Check(RunTask({ .Type = Task_Restore, .Place = own }).Result == Outcome_Replaced && g_Saves[1].Commits == 0, "and nothing is restored below the other game");
    RemoveTools();
    g_Clock += 60;
    Check(RunTask({ .Type = Task_Restore, .Place = own }).Result == Outcome_Done && g_Saves[1].Committed == GetFiles(2), "once it's gone, the save can be restored");
    SetSave(GetFiles(4), 1);
    Play(Rally);
    Check(GetBackupFiles({ Rally, user, FindSave(Rally, user)->Backups[0].Name }) == GetFiles(4), "and is backed up again");
}

// seedswap puts a game in a title without looking for the other tools. they forget what they had there only when they are opened again
static void TestSwapOverRecord()
{
    static const std::string folder = Contents_ + "0100000000010000";
    const auto set_record = [](int kind)
    {
        // mods of the installed game
        SetFlow(0, "0000000000000000", "");
        RemoveFiles("/nx2/moss/direct.txt");
        SetFile("/nx2/moss/info.txt", "title_id=0100000000010000\ntitle=Pepper Rally\n");
        // or games whose files were deleted
        if (kind == 2)
            SetLayered("moss 0100000000010000 0 0100000000010000 0 1 1\n");
        else if (kind == 3)
            SetLayered("moss 0100000000010000 0 0100000000010000 0 1\n");
        RemoveFiles(folder);
        if (kind < 2)
            SetFile(folder + "/romfs.host/a", "mod");
    };
    for (int kind = 0; kind < 4; kind++)
    {
        Reset();
        Restart();
        AddSave(Rally, 1, GetFiles(1));
        AddSave(Rally, 2, GetFiles(2));
        Play(Rally);
        const BackupPlace own = GetPlace(0);
        set_record(kind);
        SetSwap("01000000000a0000", "name=Other\ntitle_id=01000000000a0000\n");
        if (kind != 0)
            SetFile(folder + "/exefs/main.npdm", "code");
        if (kind == 1)
            SetFile(folder + "/exefs.seedswap", "");
        g_WantedSettings.Count = 2;
        for (int i = 0; i < 4; i++)
        {
            SetSave(GetFiles(10 + i));
            Play(Rally);
        }
        Check(FindOwner().Name == "Other" && IsReplaced("Other", Rally, 1) && GetBackups(Hidden).size() == 2, "a game of seedswap is known although the record of another tool is still there");
        Check(GetBackups().size() == 1 && GetBackupFiles(own) == GetFiles(1), "and doesn't push out the backups of the title");
    }
    RemoveTools();
}

static size_t CountIn(const Library& library)
{
    size_t count = 0;
    for (const GameBackups& game : library)
        for (const SaveBackups& save : game.Saves)
            count += save.Backups.size();
    return count;
}

// a title can have a save for each edition, but a tool only swaps the one of the edition that it was told
static void TestEditionsOfTitle()
{
    static constexpr u64 new_rally = 0x0400000000010000;
    static const std::string user = "00000000000000010000000000000005";
    const auto set_tool = [](int tool)
    {
        if (tool == 0)
        {
            SetSwap("01000000000a0000", "name=Moss Harbor\ntitle_id=01000000000a0000\n");
            RemoveFiles(Contents_ + "0100000000010000");
            PutSwapGame("0400000000010000");
            SetFile(SwapData + "state.ini", "active=\nactive.0100000000010000=\nactive.0400000000010000=01000000000a0000\nhost=0400000000010000\n");
            return;
        }
        if (tool == 1)
            SetLayered("moss 0100000000010000 0 0400000000010000 1 1\n");
        else
            SetFlow(1, "0400000000010000", "sdmc:/nx2/moss/save-lfs");
        SetFile("/nx2/moss/direct.txt", "01000000000a0000 1 Moss Harbor\n");
    };
    static constexpr const char* tools[] = { "seedswap", "nx2-layered", "nx2-flow" };
    for (int tool = 0; tool < 3; tool++)
        for (const bool is_old_first : { true, false }) // the console lists them in any order
        {
            const size_t old_save = is_old_first ? 0 : 1, new_save = 1 - old_save;
            Reset();
            Restart();
            AddSave(is_old_first ? Rally : new_rally, 1, GetFiles(1));
            AddSave(is_old_first ? new_rally : Rally, 1, GetFiles(2));
            Play(Rally);
            const BackupPlace own = { Rally, user, FindSave(Rally, user)->Backups[0].Name };
            set_tool(tool);
            Check(IsReplaced("Moss Harbor", Rally, old_save) && FindOwner(new_rally, new_save).Id == Hidden, tools[tool]);
            SetSave(GetFiles(3), new_save);
            Play(new_rally);
            const Tree before = g_Saves[old_save].Committed;
            Check(CountIn(g_Library) == 3 && GetBackupFiles(GetPlace(0, Hidden)) == GetFiles(3), "only the swapped save is backed up as the other game");
            SetSave(GetFiles(4), new_save);
            g_Clock += 60;
            Check(RunTask({ .Type = Task_Restore, .Place = GetPlace(0, Hidden) }).Result == Outcome_Done && g_Saves[new_save].Committed == GetFiles(3) && g_Saves[old_save].Committed == before, "and replaced by its backup");
            Check(RunTask({ .Type = Task_Restore, .Place = own }).Result == Outcome_Replaced && g_Saves[old_save].Commits == 0, "the save of the other edition stays as it is");
        }
    RemoveTools();
}

static void TestSwapped()
{
    static const std::string slot = "@seedswap-01000000000a0000", info = "name=Moss Harbor\ntitle_id=01000000000a0000\n";
    const auto start = []
    {
        Reset();
        Restart();
        AddSave(Rally, 1, GetFiles(1));
        AddSave(Rally, 2, GetFiles(2));
        Play(Rally);
        SetSwap("01000000000a0000", info);
        SetSave(GetFiles(3));
        g_HasMessage = false;
    };
    start();
    const BackupPlace own = GetNewest(Rally, "");
    g_Program = Rally;
    Run();
    Check(g_Manager.Running == Rally && g_Manager.Playing == Hidden && g_Manager.RunningName == "Moss Harbor" && Manager_IsRunning(Rally) && Manager_IsRunning(Hidden), "the game that is really played is known");
    g_Program = 0;
    Run();
    const BackupPlace hidden = GetNewest(Hidden, slot);
    Check(CountBackups(Rally, "") == 1 && CountBackups(Hidden, slot) == 1 && GetBackupFiles(hidden) == GetFiles(3), "a game in another title has its own backups");
    Check(g_HasMessage && g_Message.Game == "Moss Harbor" && Backups_Find(g_Library, hidden)->Game == "Moss Harbor" && Backups_Find(g_Library, hidden)->Tool == "SeedSwap", "with its own name");
    Restart();
    Run();
    Check(Backups_Find(g_Library, hidden) != nullptr && Backups_Find(g_Library, hidden)->Tool == "SeedSwap", "also after a restart");

    g_WantedSettings.Count = 1;
    for (int i = 4; i < 7; i++)
    {
        SetSave(GetFiles(i));
        Play(Rally);
    }
    Check(CountBackups(Hidden, slot) == 1 && Backups_Find(g_Library, own) != nullptr, "too many of them don't push out those of the title");
    g_WantedSettings = {};
    g_WantedSettings.SetLeftOut(Hidden, true);
    SetSave(GetFiles(7));
    g_HasMessage = false;
    Play(Rally);
    Check(GetBackupFiles(GetNewest(Hidden, slot)) == GetFiles(6) && !g_HasMessage, "it can be left out");
    g_WantedSettings = {};
    g_WantedSettings.SetLeftOut(Rally, true);
    Play(Rally);
    Check(GetBackupFiles(GetNewest(Hidden, slot)) == GetFiles(7), "but not by leaving out the title");
    g_WantedSettings = {};

    Check(RunTask({ .Type = Task_Restore, .Place = own }).Result == Outcome_Replaced && g_Saves[0].Commits == 0, "a backup of the title isn't restored over it");
    const BackupPlace newest = GetNewest(Hidden, slot);
    SetSave(GetFiles(8));
    g_Clock += 60;
    Check(RunTask({ .Type = Task_Restore, .Place = newest }).Result == Outcome_Done && g_Saves[0].Committed == GetFiles(7) && GetBackupFiles(GetNewest(Hidden, slot)) == GetFiles(8), "one of the game is");
    SetSave(GetFiles(1));
    RemoveTools();
    const int commits = g_Saves[0].Commits;
    Check(RunTask({ .Type = Task_Restore, .Place = newest }).Result == Outcome_NotInPlace && g_Saves[0].Commits == commits, "but not into the title once it's back");
    Check(RunTask({ .Type = Task_Restore, .Place = newest, .Target = { Hidden, own.Key } }).Result == Outcome_NoSave && g_Saves[0].Commits == commits, "or the installed game, as long as that has no save");

    // the game is installed too
    AddSave(Hidden, 1, GetFiles(20));
    AddSave(Hidden, 2, GetFiles(21));
    SetSwap("01000000000a0000", info);
    SetSave(GetFiles(9));
    g_Clock += 60;
    Check(MakeNow(Hidden) == Outcome_Done && CountBackups(Hidden, "") == 1 && GetBackupFiles(GetNewest(Hidden, slot)) == GetFiles(9), "both of its saves are backed up");
    const BackupPlace other = GetNewest(Hidden, slot);
    g_Clock += 60;
    Check(RunTask({ .Type = Task_Restore, .Place = other, .Target = { Hidden, own.Key } }).Result == Outcome_Done && g_Saves[2].Committed == GetFiles(9) && g_Saves[0].Committed == GetFiles(9), "one can be restored into the other");
    const BackupPlace installed = GetNewest(Hidden, "");
    SetSave(GetFiles(10));
    g_Clock += 60;
    Check(RunTask({ .Type = Task_Restore, .Place = installed, .Target = { Hidden, own.Key + slot } }).Result == Outcome_Done && g_Saves[0].Committed == GetBackupFiles(installed), "and the other way around");
    const std::string other_user = g_Library.back().Saves.back().Key;
    Check(RunTask({ .Type = Task_Restore, .Place = installed, .Target = { Hidden, other_user } }).Result == Outcome_Failed && g_Saves[3].Committed == GetFiles(21), "but not for another user");
    g_Program = Rally;
    Run();
    SetSave(GetFiles(11), 2);
    Check(MakeNow(Hidden) != Outcome_Failed && !g_HasMisusedSave, "a save that a game uses isn't opened");
    g_Program = 0;
    Run();

    // the title is started while its save is replaced
    bool ok = true;
    int stopped = 0;
    for (int step = 0, is_done = false; !is_done; step++)
    {
        start();
        Play(Rally);
        const BackupPlace place = GetNewest(Hidden, slot);
        SetSave(GetFiles(5));
        g_Clock += 60;
        g_AtStep = AtStep_GameStarts;
        g_StartedAtStep = Rally;
        g_StepsLeft = step;
        const Outcome outcome = RunTask({ .Type = Task_Restore, .Place = place }).Result;
        is_done = g_StepsLeft >= 0;
        g_StepsLeft = -1;
        g_AtStep = AtStep_PowerCut;
        stopped += outcome == Outcome_Stopped;
        ok = ok && (outcome == Outcome_Done ? g_Saves[0].Committed == GetFiles(3) : outcome == Outcome_Stopped && g_Saves[0].Committed == GetFiles(5) && !g_WasCommittedAtStep);
    }
    Check(ok && stopped > 5, "starting the title stops a restore into it, if nothing was replaced yet");
    start();
    g_Program = Rally;
    Run();
    const Report all = RunTask({ .Type = Task_MakeAll });
    Check(all.Skipped == 1 && all.Replaced == 2 && all.Done == 0 && !g_HasMisusedSave, "backing up all leaves out what is in the title that runs");
    Check(std::none_of(g_Manager.Targets.begin(), g_Manager.Targets.end(), [](const Target& target) { return target.Place.Id == Rally && target.Place.Key == GetNewest(Rally, "").Key; }), "the save of the title can't be replaced meanwhile");
    Manager_Dismiss();
    SetSave(GetFiles(12));
    g_Clock += 60;
    g_Program = 0;
    Run();
    Check(g_Manager.Last.Id == Hidden && g_Manager.Last.Result == Outcome_Done, "the message is about the game");

    // the game itself runs, from its own title
    start();
    AddSave(Hidden, 1, GetFiles(8));
    g_Program = Hidden;
    Run();
    const Report others = RunTask({ .Type = Task_MakeAll });
    Check(others.Skipped == 1 && CountBackups(Hidden, slot) == 1 && !g_HasMisusedSave, "its save in another title is still backed up");
    g_Program = 0;
    Run();

    // why there's nothing to back up
    start();
    Play(Rally);
    g_Saves.pop_back();
    Check(MakeNow(Rally) == Outcome_Replaced && g_LastLog == "Pepper Rally, backing up now: another game is in its place", "the title has another save now, and the log says so");
    SetFile(SwapData + "journal.ini", "");
    g_Program = Bay;
    Run();
    Check(std::none_of(g_Manager.Targets.begin(), g_Manager.Targets.end(), [](const Target& target) { return target.Place.Id == Rally; }), "a save can't be chosen while it isn't known whose it is");
    g_Program = 0;
    Run();
    Check(MakeNow(Rally) == Outcome_Unclear && MakeNow(Hidden) == Outcome_Unclear && RunTask({ .Type = Task_Restore, .Place = GetNewest(Hidden, slot) }).Result == Outcome_Unclear, "a switch isn't finished");
    RemoveTools();
    Check(MakeNow(Hidden) == Outcome_NotInPlace && MakeNow(Bay) == Outcome_NoSave, "the game isn't there anymore, or never was");

    // the one before is shown, too
    start();
    MakeNow(Rally);
    SetSave(GetFiles(6), 1);
    g_Clock += 60;
    g_WantedSettings.SetLeftOut(Bay, true);
    g_Tasks.push_back({ .Type = Task_Make, .Id = Rally });
    g_Tasks.push_back({ .Type = Task_Closed, .Id = Bay });
    Run();
    Check(g_Manager.Games.size() == g_Library.size() && g_Manager.Games[0].Saves.size() == g_Library[0].Saves.size() && CountIn(g_Manager.Games) == CountIn(g_Library), "the menu has all backups after a game that is left out");
    g_WantedSettings = {};

    // a switch that isn't finished
    start();
    SetFile(SwapData + "journal.ini", "to=x\n");
    Play(Rally);
    Check(g_HasMessage && g_Message.Result == Outcome_Unclear && g_Library.size() == 1 && CountBackups(Rally, "") == 1, "if it isn't clear whose save it is, it isn't backed up, and the user is told");
    Check(RunTask({ .Type = Task_Restore, .Place = GetNewest(Rally, "") }).Result == Outcome_Unclear && g_Saves[0].Committed == GetFiles(3), "or replaced");
    Check(RunTask({ .Type = Task_MakeAll }).Failed == 2, "also with all");

    // it ends while the save is copied
    start();
    g_OnRead = [] { RemoveFiles("/switch"); };
    Check(RunTask({ .Type = Task_Closed, .Id = Rally }).Result == Outcome_Unclear && g_Library.size() == 1 && CountBackups(Rally, "") == 1 && AreBackupsComplete() && IsClean(), "a backup is thrown away if another game was put there meanwhile");
    start();
    Play(Rally);
    SetSave(GetFiles(5));
    int read = 0;
    g_OnRead = [&]
    {
        // the last file that is read before the save is opened for writing
        if (++read && !g_Saves[0].IsOpen && CountBackups(Hidden, slot) == 2)
            RemoveFiles("/switch");
    };
    g_Clock += 60;
    Check(RunTask({ .Type = Task_Restore, .Place = GetNewest(Hidden, slot) }).Result == Outcome_Unclear && g_Saves[0].Commits == 0 && !HasMarker(), "and nothing is restored");
    g_OnRead = nullptr;

    // the tools' files are only read
    start();
    const auto get_tools = [] { Tree files; for (const auto& [path, data] : g_Sd.Now) if (!path.starts_with(Root) && path != "/config") files[path] = data; return files; };
    const Tree tools = get_tools();
    Play(Rally);
    RunTask({ .Type = Task_MakeAll });
    RunTask({ .Type = Task_Restore, .Place = GetNewest(Hidden, slot) });
    Check(get_tools() == tools, "the files of the tools don't change");
}

// saves can have the id of either edition, and a game can be installed after it was in another title
static void TestSwappedEditions()
{
    static constexpr u64 new_hidden = 0x04000000000A0000;
    static const std::string user = "00000000000000010000000000000005";
    for (const u64 installed : { Hidden, new_hidden })
        for (const std::string swapped : { "01000000000a0000", "04000000000a0000" })
        {
            const std::string key = user + "@seedswap-" + swapped;
            Reset();
            Restart();
            AddSave(Rally, 1, GetFiles(2)).Journal = 0x10000;
            SetSwap(swapped, "");
            MakeNow(Hidden);
            AddSave(installed, 1, {}).Journal = 0x10000;
            Check(g_Library.size() == 1 && g_Library[0].Saves[0].Id == Hidden && g_Library[0].Saves[0].Key == key, "a game in another title always has the same folder");
            Restart();
            Run();
            const Task task = { .Type = Task_Restore, .Place = { Hidden, key, GetBackups(Hidden)[0].Name }, .Target = { installed, user } };
            // cut off, in the empty save of the game that was installed later
            g_AtStep = AtStep_PowerCut;
            for (int step = 0; g_Saves[1].Commits == 0; step++)
                try
                {
                    g_StepsLeft = step;
                    RunTask(task);
                }
                catch (PowerCut&)
                {
                    Restart();
                    Run();
                }
            g_StepsLeft = -1;
            Restart();
            Run();
            const SaveBackups* save = FindSave(installed, user);
            Check(HasMarker() && save != nullptr && save->IsIncomplete && !FindSave(Hidden, key)->IsIncomplete && g_Library.size() == 1, "if restoring it there is cut off, that's known after a restart");
            Check(RunTask(task).Result == Outcome_Done && g_Saves[1].Committed == GetFiles(2) && !HasMarker(), "and it can be done again");
            SetSave(GetFiles(3), 1);
            g_Clock += 60;
            MakeNow(new_hidden);
            Check(g_Library.size() == 1 && g_Library[0].Saves.size() == 2, "both saves are in one list");
        }

    // both editions have a save
    Reset();
    Restart();
    AddSave(Hidden, 1, GetFiles(1));
    AddSave(new_hidden, 1, GetFiles(2));
    MakeNow(Hidden);
    Check(g_Library.size() == 1 && g_Library[0].Saves.size() == 2, "two editions with a save each have one list");
    SetSave(GetFiles(3));
    SetSave(GetFiles(4), 1);
    const Task task = { .Type = Task_Restore, .Place = { new_hidden, user, FindSave(new_hidden, user)->Backups[0].Name } };
    g_Clock += 60;
    Check(RunTask(task).Result == Outcome_Done && g_Saves[1].Committed == GetFiles(2) && g_Saves[0].Committed == GetFiles(3), "a backup goes back to the edition that it's from");
    SetSave(GetFiles(5), 1);
    g_Clock += 60;
    g_LosesWrites = true;
    RunTask(task);
    g_LosesWrites = false;
    Check(FindSave(new_hidden, user)->IsIncomplete && !FindSave(Hidden, user)->IsIncomplete, "only one of them is incomplete");
    const Task other = { .Type = Task_Restore, .Place = { Hidden, user, FindSave(Hidden, user)->Backups.back().Name } };
    g_LosesWrites = true;
    RunTask(other);
    g_LosesWrites = false;
    Check(FindSave(new_hidden, user)->IsIncomplete && FindSave(Hidden, user)->IsIncomplete, "or both are");
    PlayAndSave(new_hidden, GetFiles(6), 1);
    Check(!FindSave(new_hidden, user)->IsIncomplete && FindSave(Hidden, user)->IsIncomplete, "until that edition saves");
    RunTask(other);
    Check(!HasMarker(), "or it's restored again");
    SetSave(GetFiles(3));
    g_Saves.pop_back();
    Check(RunTask(task).Result == Outcome_NoSave && g_Saves[0].Committed == GetFiles(3), "without its save, the other one isn't replaced");
}

// backups that can't be read are still there
static void TestUnreadBackups()
{
    Reset();
    Restart();
    AddSave(Rally, 1, GetFiles(1));
    AddSave(Bay, 1, GetFiles(2));
    MakeNow(Rally);
    MakeNow(Bay);
    const BackupPlace place = GetPlace(0);
    SetSave({});
    g_LosesWrites = true;
    RunTask({ .Type = Task_Restore, .Place = place });
    g_LosesWrites = false;
    const std::string path = GetFolder(place) + "/info.ini", info = *g_Sd.Now[path];
    g_Sd.Now[path] = "size = x\n";
    Restart();
    Run();
    Check(HasMarker() && g_Library.size() == 1, "a backup with a mistake isn't listed");
    RunTask({ .Type = Task_Delete, .Place = GetPlace(0, Bay) });
    Check(HasMarker() && g_Library.empty(), "deleting another one doesn't forget that its save is incomplete");
    g_Sd.Now[path] = info;
    Restart();
    Run();
    Check(g_Library.size() == 1 && g_Library[0].Saves[0].IsIncomplete, "that's known again when it can be read");

    g_CantListSaves = true;
    PlayAndSave(Rally, GetFiles(3));
    Check(HasMarker(), "or if it isn't known which saves there are");
    g_CantListSaves = false;
    Play(Rally);
    Check(!HasMarker(), "it's forgotten when that is known");
}

// a backup of the installed game goes into its empty save in another title, and that is cut off
static void TestSwappedInterruptions()
{
    static const std::string slot = "@seedswap-01000000000a0000";
    bool ok = true, was_incomplete = false;
    int steps = 0;
    for (bool is_done = false; !is_done; steps++)
    {
        Reset();
        Restart();
        AddSave(Rally, 1, {}).Journal = 0x10000;
        AddSave(Hidden, 1, GetFiles(1));
        SetSwap("01000000000a0000", "title_id=01000000000a0000\n");
        MakeNow(Hidden);
        const BackupPlace place = GetNewest(Hidden, "");
        const Task task = { .Type = Task_Restore, .Place = place, .Target = { Hidden, place.Key + slot } };
        g_AtStep = AtStep_PowerCut;
        g_StepsLeft = steps;
        try
        {
            ok = RunTask(task).Result == Outcome_Done && ok;
            is_done = true;
        }
        catch (PowerCut&)
        {
        }
        Restart();
        Run();
        const bool is_whole = g_Saves[0].Committed.empty() || g_Saves[0].Committed == GetFiles(1);
        was_incomplete |= HasMarker();
        ok = ok && (is_whole || HasMarker()) && Backups_Find(g_Library, place) != nullptr && !g_HasUnmarkedCommit;
        // the installed one isn't incomplete
        ok = ok && MakeNow(Hidden) != Outcome_Failed && RunTask({ .Type = Task_Restore, .Place = place }).Result == Outcome_Same;
        const Outcome again = RunTask(task).Result;
        ok = ok && (again == Outcome_Done || again == Outcome_Same) && g_Saves[0].Committed == GetFiles(1) && !HasMarker() && AreBackupsComplete();
    }
    printf("     %d steps\n", steps);
    Check(ok && was_incomplete && steps > 10, "the power goes out while an empty save is replaced");

    const auto leave_half = []
    {
        Reset();
        Restart();
        AddSave(Rally, 1, {});
        AddSave(Hidden, 1, GetFiles(1));
        SetSwap("01000000000a0000", "title_id=01000000000a0000\n");
        MakeNow(Hidden);
        const BackupPlace place = GetNewest(Hidden, "");
        g_LosesWrites = true;
        RunTask({ .Type = Task_Restore, .Place = place, .Target = { Hidden, place.Key + slot } });
        g_LosesWrites = false;
        Check(HasMarker(), "a save in another title is incomplete");
    };
    leave_half();
    Play(Hidden);
    Check(HasMarker(), "playing the installed game doesn't change that");
    RemoveTools();
    Play(Rally);
    Check(HasMarker(), "or the title itself, once the game isn't there");
    SetSwap("01000000000a0000", "title_id=01000000000a0000\n");
    PlayAndSave(Rally, GetFiles(2));
    Check(!HasMarker(), "if it saves there, it does");
    leave_half();
    while (!GetNewest(Hidden, "").Name.empty())
        RunTask({ .Type = Task_Delete, .Place = GetNewest(Hidden, "") });
    Check(!HasMarker() && g_Library.empty(), "it's forgotten when all backups are deleted");
}

int main()
{
    TestMake();
    TestUsers();
    TestCount();
    TestRestore();
    TestInterruptions();
    TestUnfinished();
    TestStopping();
    TestGames();
    TestSettings();
    TestSeedSwap();
    TestNx2();
    TestOtherUsers();
    TestSwapOverRecord();
    TestEditionsOfTitle();
    TestSwapped();
    TestSwappedEditions();
    TestUnreadBackups();
    TestSwappedInterruptions();
    return CheckResult();
}
