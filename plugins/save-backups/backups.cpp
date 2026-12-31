#include "backups.h"
#include "config.h"
#include "game_id.h"
#include "nx2-imgui/overlay.h"
#include <algorithm>
#include <stdio.h>

#define FOLDER "/config/nx2-imgui-save-backups"
static constexpr char Root[] = FOLDER "/backups", Marker[] = "restoring.txt", HalfName[] = "half.txt"; // in the folder of a save
static constexpr char Unfinished[] = ".tmp";
static constexpr int  ClockTries = 10;
static constexpr s64  ClockAgainNs = 100000000;

static FsFileSystem* GetSdCard() { return Overlay_OpenSdCard() ? fsdevGetDeviceFileSystem("sdmc") : nullptr; }

static bool LogFailure(const char* what, const std::string& path, Result rc)
{
    Overlay_Log("can't %s %s: 0x%x", what, path.c_str(), rc);
    return false;
}

static void Commit(FsFileSystem* sd)
{
    if (const Result rc = fsFsCommit(sd); R_FAILED(rc))
        LogFailure("save to", "the sd card", rc);
}

static std::string GetPath(u64 id) { return Root + ("/" + GetIdText(id)); }
static std::string GetPath(u64 id, const std::string& key) { return GetPath(id) + "/" + key; }
static std::string GetPath(const BackupPlace& place) { return GetPath(place.Id, place.Key) + "/" + place.Name; }

static bool ReplaceFile(const std::string& path, const std::string& text)
{
    return Overlay_ReplaceFile(("sdmc:" + path).c_str(), ("sdmc:" + path + Unfinished).c_str(), text.data(), text.size());
}

// the other one is still there if writing was cut off
static Result ReadText(FsFileSystem* sd, const std::string& path, std::string* out)
{
    const Result rc = Files_ReadText(sd, path, out);
    return rc == FsNotFound ? Files_ReadText(sd, path + Unfinished, out) : rc;
}

std::string Backups_GetTime()
{
    // never keep the clock open: hbmenu couldn't open it when two plugins did
    Result rc = timeInitialize();
    for (int i = 0; i < ClockTries && R_FAILED(rc); i++)
    {
        svcSleepThread(ClockAgainNs);
        rc = timeInitialize();
    }
    TimeCalendarTime time = {};
    if (R_SUCCEEDED(rc))
    {
        u64 now = 0;
        TimeCalendarAdditionalInfo info;
        rc = timeGetCurrentTime(TimeType_UserSystemClock, &now);
        if (R_SUCCEEDED(rc))
            rc = timeToCalendarTimeWithMyRule(now, &time, &info);
        timeExit();
    }
    if (R_FAILED(rc))
    {
        LogFailure("read", "the clock", rc);
        return "";
    }
    char text[48];
    snprintf(text, sizeof(text), "%04u-%02u-%02u %02u.%02u.%02u", time.year, time.month, time.day, time.hour, time.minute, time.second);
    return text;
}

// ---- info.ini

static constexpr const char* ReasonNames[] = { "closed", "asked", "restoring", "incomplete" };

static void AddContents(std::string& text, const Contents& contents, bool has_hash)
{
    Config::Add(text, "files", (int)contents.Files);
    Config::Add(text, "size", std::to_string(contents.Size));
    if (has_hash)
        Config::Add(text, "hash", GetIdText(contents.Hash));
}

static std::string FormatInfo(const Backup& backup)
{
    std::string text;
    Config::Add(text, "name", backup.Label);
    Config::Add(text, "game", backup.Game);
    Config::Add(text, "user", backup.User);
    if (!backup.Tool.empty())
        Config::Add(text, "tool", backup.Tool);
    Config::Add(text, "made", ReasonNames[backup.Made]);
    Config::Add(text, "minutes", (int)backup.Minutes);
    Config::Add(text, "keep", backup.IsKept);
    AddContents(text, backup.What, backup.HasHash);
    Config::Add(text, "save_size", std::to_string(backup.Space.Data));
    Config::Add(text, "journal_size", std::to_string(backup.Space.Journal));
    return text;
}

// returns the first wrong name, or an empty one
static std::string ParseInfo(const std::string& text, Backup* out)
{
    return std::string(Config::Read(text.c_str(), [&](std::string_view name, std::string_view raw)
    {
        const std::string_view value = Config::Trim(raw);
        if (name == "name" || name == "game" || name == "user" || name == "tool")
        {
            (name == "name" ? out->Label : name == "game" ? out->Game : name == "user" ? out->User : out->Tool) = value;
            return true;
        }
        if (name == "made")
        {
            const auto reason = std::find(std::begin(ReasonNames), std::end(ReasonNames), value);
            if (reason == std::end(ReasonNames))
                return false;
            out->Made = (Reason)(reason - std::begin(ReasonNames));
            return true;
        }
        if (name == "minutes")
            return Config::ParseWhole(value, &out->Minutes);
        if (name == "keep")
            return Config::ParseNumber(value, 0, 1, &out->IsKept);
        if (name == "files")
            return Config::ParseWhole(value, &out->What.Files);
        if (name == "size")
            return Config::ParseWhole(value, &out->What.Size);
        if (name == "hash")
            return out->HasHash = Config::ParseWhole(value, &out->What.Hash, 16);
        if (name == "save_size")
            return Config::ParseWhole(value, &out->Space.Data);
        if (name == "journal_size")
            return Config::ParseWhole(value, &out->Space.Journal);
        return true;
    }));
}

// ---- the library

static SaveBackups* FindSave(Library* library, u64 id, const std::string& key)
{
    for (GameBackups& game : *library)
        for (SaveBackups& save : game.Saves)
            if (save.Id == id && save.Key == key)
                return &save;
    return nullptr;
}

static Backup* Find(Library* library, const BackupPlace& place)
{
    SaveBackups* save = FindSave(library, place.Id, place.Key);
    if (save == nullptr)
        return nullptr;
    const auto backup = std::find_if(save->Backups.begin(), save->Backups.end(), [&](const Backup& backup) { return backup.Name == place.Name; });
    return backup != save->Backups.end() ? &*backup : nullptr;
}

const Backup* Backups_Find(const Library& library, const BackupPlace& place) { return Find(const_cast<Library*>(&library), place); }

static SaveBackups* FindOrAddSave(Library* library, u64 id, const std::string& key)
{
    if (SaveBackups* save = FindSave(library, id, key); save != nullptr)
        return save;
    auto game = std::find_if(library->begin(), library->end(), [&](const GameBackups& game) { return IsSameGame(game.Id, id); });
    if (game == library->end())
        game = library->insert(game, GameBackups{ id, {} });
    return &game->Saves.emplace_back(SaveBackups{ .Id = id, .Key = key });
}

// newest first
static void Add(Library* library, u64 id, const std::string& key, const Backup& backup)
{
    SaveBackups* save = FindOrAddSave(library, id, key);
    const auto place = std::find_if(save->Backups.begin(), save->Backups.end(), [&](const Backup& other) { return other.Name < backup.Name; });
    save->Backups.insert(place, backup);
}

static bool RemoveFile(FsFileSystem* sd, const std::string& path)
{
    bool ok = true;
    for (const std::string& file : { path, path + Unfinished })
        if (const Result rc = Files_RemoveFile(sd, file); R_FAILED(rc) && rc != FsNotFound)
            ok = LogFailure("remove", file, rc);
    Commit(sd);
    return ok;
}

static bool RemoveHalf(FsFileSystem* sd, SaveBackups* save)
{
    if (!RemoveFile(sd, GetPath(save->Id, save->Key) + "/" + HalfName))
        return false;
    save->Half.reset();
    return true;
}

static bool RemoveMarker(FsFileSystem* sd, u64 id, const std::string& key)
{
    const std::string path = GetPath(id, key) + "/";
    return RemoveFile(sd, path + Marker) && RemoveFile(sd, path + HalfName); // without a marker, the other one isn't used
}

// removes saves without backups. one that is incomplete stays while the game has backups that can be restored in it
static bool RemoveEmpty(FsFileSystem* sd, Library* library)
{
    bool ok = true;
    for (GameBackups& game : *library)
    {
        const bool is_empty = std::all_of(game.Saves.begin(), game.Saves.end(), [](const SaveBackups& save) { return save.Backups.empty(); });
        for (const SaveBackups& save : game.Saves)
            if (is_empty && save.IsIncomplete && !save.HasUnread)
                ok = RemoveMarker(sd, save.Id, save.Key) && ok; // or it would be about the next backups
        std::erase_if(game.Saves, [&](const SaveBackups& save) { return save.Backups.empty() && (is_empty || !save.IsIncomplete); });
    }
    std::erase_if(*library, [](const GameBackups& game) { return game.Saves.empty(); });
    return ok;
}

// calls use for each folder in it. one that isn't there is empty
template<typename F> static bool ForEachFolder(FsFileSystem* sd, const std::string& path, const CanGoOn& can_go_on, F&& use, bool* out_has_marker = nullptr)
{
    std::vector<FileEntry> entries;
    const Result rc = Files_List(sd, path, &entries);
    if (R_FAILED(rc))
        return rc == FsNotFound || LogFailure("read", path, rc);
    bool ok = true;
    for (const FileEntry& entry : entries)
    {
        if (!can_go_on())
            return false;
        if (entry.IsFolder)
            ok = use(entry.Name) && ok;
        else if (out_has_marker != nullptr && entry.Name == Marker)
            *out_has_marker = true;
    }
    return ok;
}

static bool ReadInfo(FsFileSystem* sd, const BackupPlace& place, Backup* out)
{
    const std::string path = GetPath(place) + "/info.ini";
    std::string text;
    if (const Result rc = ReadText(sd, path, &text); R_FAILED(rc))
        return LogFailure("read", path, rc);
    *out = { .Name = place.Name };
    const std::string wrong = ParseInfo(text, out);
    if (!wrong.empty())
        Overlay_Log("invalid '%s' in %s", wrong.c_str(), path.c_str());
    return wrong.empty();
}

static bool ReadBackup(FsFileSystem* sd, const BackupPlace& place, const Library& known, Library* out)
{
    const std::string path = GetPath(place);
    // it was cut off
    if (path.ends_with(Unfinished))
    {
        const Result rc = Files_RemoveFolder(sd, path);
        return R_SUCCEEDED(rc) || LogFailure("remove", path, rc);
    }
    if (const Backup* backup = Backups_Find(known, place); backup != nullptr)
    {
        Add(out, place.Id, place.Key, *backup);
        return true;
    }
    Backup backup;
    if (!ReadInfo(sd, place, &backup))
        return false;
    Add(out, place.Id, place.Key, backup);
    return true;
}

static std::optional<Contents> ReadHalf(FsFileSystem* sd, u64 id, const std::string& key)
{
    const std::string path = GetPath(id, key) + "/" + HalfName;
    std::string text;
    if (const Result rc = Files_ReadText(sd, path, &text); R_FAILED(rc))
    {
        if (rc != FsNotFound)
            LogFailure("read", path, rc);
        return std::nullopt;
    }
    Backup half = {};
    return ParseInfo(text, &half).empty() && half.HasHash ? std::optional(half.What) : std::nullopt;
}

static bool ReadSave(FsFileSystem* sd, u64 id, const std::string& key, const Library& known, const CanGoOn& can_go_on, Library* out)
{
    bool has_marker = false;
    const bool ok = ForEachFolder(sd, GetPath(id, key), can_go_on, [&](const std::string& name) { return ReadBackup(sd, { id, key, name }, known, out); }, &has_marker);
    if (has_marker)
    {
        SaveBackups* save = FindOrAddSave(out, id, key);
        save->IsIncomplete = true;
        save->Half = ReadHalf(sd, id, key);
    }
    if (SaveBackups* save = FindSave(out, id, key); save != nullptr)
        save->HasUnread = !ok;
    return ok;
}

bool Backups_Read(Library* library, const CanGoOn& can_go_on)
{
    FsFileSystem* sd = GetSdCard();
    if (sd == nullptr)
        return false;
    Library read;
    const bool ok = ForEachFolder(sd, Root, can_go_on, [&](const std::string& game)
    {
        u64 id = 0;
        if (game.size() != 16 || !Config::ParseWhole(game, &id, 16))
            return true;
        return ForEachFolder(sd, GetPath(id), can_go_on, [&](const std::string& key) { return ReadSave(sd, id, key, *library, can_go_on, &read); });
    });
    if (!can_go_on())
        return false;
    // the backups can have been deleted by hand
    const bool is_clean = RemoveEmpty(sd, &read);
    *library = std::move(read);
    return ok && is_clean;
}

bool Backups_Edit(Library* library, const BackupPlace& place, const std::string& label, bool is_kept)
{
    FsFileSystem* sd = GetSdCard();
    Backup* backup = Find(library, place);
    Backup changed;
    // the user can have changed it since
    if (sd == nullptr || backup == nullptr || !ReadInfo(sd, place, &changed))
        return false;
    changed.Label = label;
    changed.IsKept = is_kept;
    if (!ReplaceFile(GetPath(place) + "/info.ini", FormatInfo(changed)))
        return false;
    *backup = changed;
    return true;
}

bool Backups_Delete(Library* library, const BackupPlace& place)
{
    FsFileSystem* sd = GetSdCard();
    if (sd == nullptr)
        return false;
    // or half of it could be taken for a backup if this is cut off
    const std::string path = GetPath(place), gone = path + Unfinished;
    if (const Result rc = Files_RenameFolder(sd, path, gone); R_FAILED(rc))
        return LogFailure("rename", path, rc);
    if (SaveBackups* save = FindSave(library, place.Id, place.Key); save != nullptr)
        std::erase_if(save->Backups, [&](const Backup& backup) { return backup.Name == place.Name; });
    RemoveEmpty(sd, library);
    const Result rc = Files_RemoveFolder(sd, gone);
    Commit(sd);
    return R_SUCCEEDED(rc) || LogFailure("remove", gone, rc);
}

// ---- making one

static Outcome GetOutcome(Result rc)
{
    if (rc == FilesStopped)
        return Outcome_Stopped;
    if (rc == FsInUse)
        return Outcome_InUse;
    return Files_IsCardFull(rc) ? Outcome_CardFull : Outcome_Failed;
}

static Outcome Fail(const char* what, const std::string& path, Result rc)
{
    if (rc != FilesStopped)
        LogFailure(what, path, rc);
    return GetOutcome(rc);
}

static std::string GetName(const Save& save)
{
    return "the save " + GetIdText(save.Id) + "/" + save.Key + (save.Id != save.Title ? " in " + GetIdText(save.Title) : "");
}

static Outcome LogUnclear(const Save& save)
{
    Overlay_Log("it isn't clear which game has the save of %s now", GetIdText(save.Title).c_str());
    return Outcome_Unclear;
}

void Backups_DeleteOld(Library* library, const BackupPlace& newest, int max_count, const std::function<bool(const BackupPlace&)>& is_wanted)
{
    std::vector<BackupPlace> old;
    int count = 1;
    for (const Backup& backup : FindSave(library, newest.Id, newest.Key)->Backups)
        // with a wrong clock, the newest one can be anywhere
        if (!backup.IsKept && backup.Name != newest.Name && ++count > max_count)
            old.push_back({ newest.Id, newest.Key, backup.Name });
    for (const BackupPlace& place : old)
    {
        // the user can have changed it since, to keep it
        Backup backup;
        if (!ReadInfo(GetSdCard(), place, &backup))
            continue;
        *Find(library, place) = backup;
        if (!backup.IsKept && !is_wanted(place))
            Backups_Delete(library, place);
    }
}

static bool IsIncomplete(Library* library, u64 id, const std::string& key)
{
    const SaveBackups* save = FindSave(library, id, key);
    return save != nullptr && save->IsIncomplete;
}

Outcome Backups_Make(Library* library, const Save& save, const std::string& game, Reason reason, u32 minutes, const CanGoOn& can_go_on, Backup* out)
{
    FsFileSystem* sd = GetSdCard();
    if (sd == nullptr)
        return Outcome_Failed;
    if (!can_go_on())
        return Outcome_Stopped;
    if (!save.IsKnown)
        return LogUnclear(save);
    // or what the other game wrote would be a backup of this one
    if (!save.Replaced.empty())
        return Outcome_Replaced;
    // it would look like any other backup
    if ((reason == Reason_Asked || reason == Reason_Closed) && IsIncomplete(library, save.Id, save.Key))
    {
        Overlay_Log("%s is incomplete, so it isn't backed up", GetName(save).c_str());
        return Outcome_Incomplete;
    }
    Backup backup = { .Game = game, .Tool = save.Tool, .Made = reason, .Minutes = minutes, .HasHash = true };
    if (const Result rc = Saves_GetSpace(save, &backup.Space); R_FAILED(rc))
        return Fail("read the size of", GetName(save), rc);
    OpenSave open;
    if (const Result rc = open.Open(save, true); R_FAILED(rc))
        return rc == FsNotFound ? Outcome_NoSave : Fail("open", GetName(save), rc);
    if (!Saves_IsStillFrom(save))
        return LogUnclear(save);
    const Folder from = { &open.Fs, "" };
    if (const Result rc = Files_ReadContents(from, can_go_on, &backup.What); R_FAILED(rc))
        return Fail("read", GetName(save), rc);
    *out = backup;
    if (backup.What.Files == 0)
        return Outcome_NoSave;
    if (const SaveBackups* known = FindSave(library, save.Id, save.Key); known != nullptr)
        for (const Backup& other : known->Backups)
        {
            if (other.What != backup.What)
                continue;
            // its files can be damaged, or changed by the user
            const std::string path = GetPath({ save.Id, save.Key, other.Name }) + "/files";
            Contents there;
            const Result rc = Files_ReadContents({ sd, path }, can_go_on, &there);
            if (rc == FilesStopped)
                return Outcome_Stopped;
            if (R_SUCCEEDED(rc) && there == backup.What)
            {
                *out = other;
                return Outcome_Same;
            }
            Overlay_Log("%s has changed since the backup: 0x%x", path.c_str(), rc);
        }

    BackupPlace place = { save.Id, save.Key, Backups_GetTime() };
    if (place.Name.empty())
        return Outcome_Failed;
    // the clock can be set back
    for (int number = 2; Find(library, place) != nullptr; number++)
        place.Name = place.Name.substr(0, 19) + "-" + std::to_string(number);
    backup.Name = place.Name;
    backup.User = Saves_GetUserName(save);

    const std::string path = GetPath(place), unfinished = path + Unfinished;
    Contents copied = {};
    Result rc = Files_MakeFolder(sd, unfinished + "/files");
    if (R_SUCCEEDED(rc))
        rc = Files_Copy(from, { sd, unfinished + "/files" }, can_go_on, &copied);
    // a tool can have replaced the save just before it was opened, and only written that down since. if copying took less time
    // than that, it isn't noticed
    const bool is_same_game = Saves_IsStillFrom(save);
    open.Close();
    Outcome outcome = R_FAILED(rc) ? Fail("copy to", unfinished, rc) : is_same_game ? Outcome_Done : LogUnclear(save);
    if (outcome == Outcome_Done && copied != backup.What)
    {
        Overlay_Log("%s changed while it was copied", GetName(save).c_str());
        outcome = Outcome_Failed;
    }
    if (outcome == Outcome_Done && !ReplaceFile(unfinished + "/info.ini", FormatInfo(backup)))
        outcome = Outcome_Failed;
    if (outcome == Outcome_Done && R_FAILED(rc = Files_RenameFolder(sd, unfinished, path)))
        outcome = Fail("rename", unfinished, rc);
    if (outcome != Outcome_Done)
    {
        // if this fails too, it's done with the next Backups_Read()
        (void)Files_RemoveFolder(sd, unfinished);
        return outcome;
    }
    Commit(sd);
    Add(library, save.Id, save.Key, backup);
    *out = backup;
    return Outcome_Done;
}

// ---- restoring one

// it can have no backups yet, if it was empty
static bool SetIncomplete(FsFileSystem* sd, Library* library, const Save& save, const std::string& name)
{
    SaveBackups* backups = FindOrAddSave(library, save.Id, save.Key);
    const std::string path = GetPath(save.Id, save.Key);
    // or if this is cut off, it would look like the game has saved
    if (!RemoveHalf(sd, backups))
        return false;
    if (backups->IsIncomplete)
        return true;
    if (const Result rc = Files_MakeFolder(sd, path); R_FAILED(rc))
        return LogFailure("make", path, rc);
    return backups->IsIncomplete = ReplaceFile(path + "/" + Marker, name);
}

// if the marker can't be removed, it's tried again when the game has saved
static void SetComplete(FsFileSystem* sd, Library* library, u64 id, const std::string& key)
{
    SaveBackups* save = FindSave(library, id, key);
    if (save != nullptr && save->IsIncomplete)
        save->IsIncomplete = !RemoveMarker(sd, id, key);
    RemoveEmpty(sd, library);
}

// also if it has the save of another game now
static bool HasTitle(const std::vector<Save>& saves, u64 title, std::string_view user)
{
    return std::any_of(saves.begin(), saves.end(), [&](const Save& save) { return save.Title == title && GetUserKey(save.Key) == user; });
}

static Result ReadContents(const Save& save, const CanGoOn& can_go_on, Contents* out)
{
    if (!can_go_on())
        return FilesStopped;
    OpenSave open;
    const Result rc = open.Open(save, true);
    return R_SUCCEEDED(rc) ? Files_ReadContents({ &open.Fs, "" }, can_go_on, out) : rc;
}

Outcome Backups_CheckIncomplete(Library* library, const std::vector<Save>& saves, bool has_played, const std::function<CanGoOn(u64)>& get_can_go_on)
{
    FsFileSystem* sd = GetSdCard();
    if (sd == nullptr)
        return Outcome_Failed;
    Outcome outcome = Outcome_Done;
    std::vector<SavePlace> complete;
    for (GameBackups& game : *library)
        for (SaveBackups& save : game.Saves)
        {
            if (!save.IsIncomplete)
                continue;
            const auto now = std::find_if(saves.begin(), saves.end(), [&](const Save& now) { return now.IsKnown && now.Id == save.Id && now.Key == save.Key; });
            if (now == saves.end())
            {
                // or a tool has put it aside
                if (GetUserKey(save.Key) == save.Key && !HasTitle(saves, save.Id, save.Key))
                    complete.push_back({ save.Id, save.Key }); // it was deleted
                continue;
            }
            // what another game writes into it doesn't make it complete
            if (!now->Replaced.empty())
            {
                if (save.Half)
                    RemoveHalf(sd, &save);
                continue;
            }
            if (save.Half && !has_played)
                continue;
            Contents contents;
            if (const Result rc = ReadContents(*now, get_can_go_on(now->Title), &contents); R_FAILED(rc))
                outcome = Fail("read", GetName(*now), rc);
            else if (!Saves_IsStillFrom(*now))
                continue;
            else if (!save.Half)
            {
                save.Half = contents;
                std::string text;
                AddContents(text, contents, true);
                const std::string path = GetPath(save.Id, save.Key) + "/" + HalfName;
                (void)ReplaceFile(path, text); // or it's only known until the list is read again
            }
            else if (*save.Half != contents)
                complete.push_back({ save.Id, save.Key });
        }
    for (const SavePlace& save : complete)
        SetComplete(sd, library, save.Id, save.Key);
    return outcome;
}

static constexpr Result OtherGame = MAKERESULT(Module_Libnx, 901);

static Result Replace(const Save& save, const Backup& backup, const Folder& from, const CanGoOn& can_go_on, Contents* out, bool* out_has_committed)
{
    // the game can have started while the sd card was written
    if (!can_go_on())
        return FilesStopped;
    SaveSpace space;
    Result rc = Saves_GetSpace(save, &space);
    // a new save can have less space than the old one had
    if (R_SUCCEEDED(rc) && space.Data < backup.Space.Data)
    {
        space = { backup.Space.Data, std::max(space.Journal, backup.Space.Journal) };
        rc = Saves_Extend(save, space);
    }
    OpenSave open;
    if (R_SUCCEEDED(rc))
        rc = open.Open(save, false);
    if (R_SUCCEEDED(rc) && !Saves_IsStillFrom(save))
        rc = OtherGame;
    Contents read = {};
    if (R_SUCCEEDED(rc))
        rc = Files_Restore(from, &open.Fs, space.Journal, can_go_on, &read, out_has_committed);
    // what is in the save now, before a game can change it
    return R_SUCCEEDED(rc) ? Files_ReadContents({ &open.Fs, "" }, [] { return true; }, out) : rc;
}

Outcome Backups_ExplainMissing(const Library& library, const std::vector<Save>& saves, u64 id)
{
    bool is_there = false, is_replaced = false;
    for (const Save& save : saves)
    {
        if (!IsSameGame(save.Title, id))
            continue;
        if (!save.IsKnown)
            return LogUnclear(save);
        is_there = true;
        is_replaced |= !IsSameGame(save.Id, id) || !save.Replaced.empty();
    }
    const bool was_elsewhere = std::any_of(library.begin(), library.end(), [&](const GameBackups& game)
    {
        return IsSameGame(game.Id, id) && std::any_of(game.Saves.begin(), game.Saves.end(), [](const SaveBackups& save) { return GetUserKey(save.Key) != save.Key; });
    });
    if (is_replaced)
        return Outcome_Replaced;
    if (!is_there && !was_elsewhere)
        return Outcome_NoSave;
    // it can be the game that a tool is putting somewhere right now
    const auto unclear = std::find_if(saves.begin(), saves.end(), [](const Save& save) { return !save.IsKnown; });
    return !is_there && unclear != saves.end() ? LogUnclear(*unclear) : Outcome_NotInPlace;
}

static Outcome ExplainMissing(FsFileSystem* sd, Library* library, const std::vector<Save>& saves, const SavePlace& target)
{
    if (GetUserKey(target.Key) != target.Key || HasTitle(saves, target.Id, target.Key))
        return Backups_ExplainMissing(*library, saves, target.Id);
    SetComplete(sd, library, target.Id, target.Key); // it was deleted
    return Outcome_NoSave;
}

Outcome Backups_Restore(Library* library, const BackupPlace& place, const SavePlace& target, const std::string& game, const std::function<CanGoOn(u64)>& get_can_go_on, std::string* out_old)
{
    FsFileSystem* sd = GetSdCard();
    Backup backup;
    if (sd == nullptr || !ReadInfo(sd, place, &backup))
        return Outcome_Failed;
    if (Find(library, place) == nullptr)
    {
        Overlay_Log("%s isn't in the list", GetPath(place).c_str());
        return Outcome_Failed;
    }
    std::vector<Save> saves;
    if (const Result rc = Saves_List(&saves); R_FAILED(rc))
        return Fail("list", "the saves", rc);
    const auto save = std::find_if(saves.begin(), saves.end(), [&](const Save& save) { return save.IsKnown && save.Replaced.empty() && save.Id == target.Id && save.Key == target.Key; });
    if (!IsSameGame(target.Id, place.Id) || GetUserKey(target.Key) != GetUserKey(place.Key))
        return Outcome_Failed;
    if (save == saves.end())
        return ExplainMissing(sd, library, saves, target);
    const auto set_complete = [&] { SetComplete(sd, library, save->Id, save->Key); };
    const CanGoOn can_go_on = get_can_go_on(save->Title);

    // before anything changes
    const Folder from = { sd, GetPath(place) + "/files" };
    Contents contents;
    if (const Result rc = Files_ReadContents(from, can_go_on, &contents); R_FAILED(rc))
    {
        const Outcome outcome = Fail("read", from.Path, rc);
        return rc == FsNotFound ? Outcome_Changed : outcome;
    }
    if (contents.Files == 0 || (backup.HasHash && contents != backup.What))
        return Outcome_Changed;

    // all old ones stay, or it could delete the one to restore
    Backup now = {};
    const bool was_incomplete = IsIncomplete(library, save->Id, save->Key);
    const Outcome made = Backups_Make(library, *save, game, was_incomplete ? Reason_Incomplete : Reason_Restoring, 0, can_go_on, &now);
    if (made != Outcome_Done && made != Outcome_Same && made != Outcome_NoSave)
        return made;
    if (made == Outcome_Done)
    {
        // it can be the only copy, and a bad sd card can lose what was written without an error
        Contents there;
        const std::string path = GetPath({ save->Id, save->Key, now.Name }) + "/files";
        if (const Result rc = Files_ReadContents({ sd, path }, can_go_on, &there); R_FAILED(rc))
            return Fail("read", path, rc);
        if (there != now.What)
        {
            Overlay_Log("%s doesn't match the save", path.c_str());
            return Outcome_Failed;
        }
    }
    if (!was_incomplete)
        *out_old = now.Name;
    if (now.What == contents)
    {
        set_complete();
        return Outcome_Same;
    }

    if (!SetIncomplete(sd, library, *save, place.Name))
    {
        if (!was_incomplete)
            RemoveMarker(sd, save->Id, save->Key);
        RemoveEmpty(sd, library);
        return Outcome_Failed;
    }
    Contents written = {};
    bool has_committed = false;
    const Result rc = Replace(*save, backup, from, can_go_on, &written, &has_committed);
    if (R_FAILED(rc) && rc != FilesStopped && rc != OtherGame)
        LogFailure("replace", GetName(*save), rc);
    const bool is_done = R_SUCCEEDED(rc) && written == contents;
    if (is_done || (!has_committed && !was_incomplete))
        set_complete();
    if (is_done)
        return Outcome_Done;
    if (rc == OtherGame)
        return LogUnclear(*save);
    if (!has_committed)
    {
        // what's full then is the console's storage
        const Outcome outcome = GetOutcome(rc);
        return outcome == Outcome_CardFull ? Outcome_Failed : outcome;
    }
    Overlay_Log("%s is incomplete", GetName(*save).c_str());
    return Outcome_Incomplete;
}
