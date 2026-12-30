// backs up and restores saves of a fake console, also when the power goes out, the game starts or something fails in between

#include "../../check.h"
#include <algorithm>
#include <stdarg.h>
#include "../../../plugins/save-backups/manager.cpp"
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

    leave_half();
    g_Program = Rally;
    Run();
    Check(!HasMarker() && !g_HasMessage && !g_Library[0].Saves[0].IsIncomplete, "if the game was started, it's forgotten");
    // its switch 2 edition has another id
    leave_half();
    Run();
    g_Program = 0x0400000000010000;
    Run();
    Check(!HasMarker() && !g_Manager.Games[0].Saves[0].IsIncomplete, "also the other edition");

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
    return CheckResult();
}
