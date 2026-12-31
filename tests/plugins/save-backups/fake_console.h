// an sd card and saves in memory. a save has a journal: nothing stays without a commit, and too many changes at once fail.
// each change is a step, where the power can go out, an error can happen or the game can start
#pragma once
#include "nx2-imgui/overlay.h"
#include <functional>
#include <map>
#include <optional>
#include <string.h>
#include <string>
#include <switch.h>
#include <time.h>
#include <vector>

struct PowerCut {};

using Tree = std::map<std::string, std::optional<std::string>>; // the data of a file, or none for a folder

struct FakeDisk
{
    Tree Now;
    // only for saves
    bool IsSave = false;
    Tree Committed;
    FsSaveDataInfo Info = {};
    s64  Space = 0x100000, Journal = 0x40000;
    s64  Changed = 0;
    bool IsOpen = false, IsReadOnly = false;
    int  OpenForWriting = 0, Commits = 0;
};

struct FakeFile { FakeDisk* Disk; std::string Path; bool Writes; };
struct FakeDir { std::vector<FsDirectoryEntry> Entries; size_t Next; };

static FakeDisk              g_Sd;
static std::vector<FakeDisk> g_Saves;
static u64    g_Ns = 1000000000;
static u64    g_Program;           // that runs, or 0
static int    g_UnknownTimes;      // how often it can't be asked
static u64    g_Clock = 1798657512; // 2026-12-30 19:05:12
static int    g_StepsLeft = -1;    // or -1
static enum { AtStep_PowerCut, AtStep_Error, AtStep_CardFull, AtStep_GameStarts } g_AtStep;
static u64    g_StartedAtStep;     // the game
static bool   g_WasCommittedAtStep; // the first save, at that time
static std::function<void()> g_OnRead; // each time a file is read
static bool   g_LosesWrites, g_LosesCardWrites; // to saves and to the sd card, without an error
static bool   g_IsStorageFull;     // the console's
static bool   g_HasUnmarkedCommit; // of a save, without a restoring.txt
static int    g_InUse;             // how often opening a save still fails
static int    g_OpenFiles, g_OpenClocks, g_OpenAccounts;
static bool   g_CantListSaves;
static bool   g_HasMisusedSave;    // a game has the save, but it was opened

static constexpr Result FakeNotFound = MAKERESULT(2, 1), FakeExists = MAKERESULT(2, 2), FakeInUse = MAKERESULT(2, 7), FakeError = MAKERESULT(2, 5000);

static Result Step()
{
    g_Ns += 100000000; // files are slow
    if (g_StepsLeft < 0 || g_StepsLeft-- != 0)
        return 0;
    switch (g_AtStep)
    {
    case AtStep_PowerCut:   throw PowerCut();
    case AtStep_Error:      return FakeError;
    case AtStep_CardFull:   return MAKERESULT(2, 39);
    case AtStep_GameStarts:
        g_Program = g_StartedAtStep;
        g_WasCommittedAtStep = g_Saves[0].Commits != 0;
        return 0;
    }
    return 0;
}

// what a restart does to open saves
[[maybe_unused]] static void Reboot()
{
    for (FakeDisk& save : g_Saves)
    {
        save.Now = save.Committed;
        save.IsOpen = false;
        save.Changed = save.OpenForWriting = 0;
    }
    g_OpenFiles = g_OpenClocks = g_OpenAccounts = 0;
    g_StepsLeft = -1;
}

// reads all of it, like the real one
static std::string FakePath(const char* path)
{
    const std::string text = std::string(path, FS_MAX_PATH).c_str();
    return text == "/" ? "" : text;
}
static FakeDisk* GetDisk(FsFileSystem* fs) { return (FakeDisk*)fs->Fake; }
static bool HasFolder(const FakeDisk& disk, const std::string& path)
{
    const auto entry = disk.Now.find(path);
    return path.empty() || (entry != disk.Now.end() && !entry->second);
}
static Result Change(FakeDisk* disk, s64 size)
{
    if (disk->IsSave && disk->IsReadOnly)
        return FakeError;
    if (const Result rc = Step(); R_FAILED(rc))
        return rc;
    disk->Changed += disk->IsSave ? size : 0;
    return disk->Changed > disk->Journal && disk->IsSave ? FakeError : 0;
}
static bool IsBelow(const std::string& path, const std::string& folder) { return path.size() > folder.size() && path.starts_with(folder) && path[folder.size()] == '/'; }

FsFileSystem* fsdevGetDeviceFileSystem(const char*) { static FsFileSystem fs = { {}, &g_Sd }; return &fs; }
bool Overlay_OpenSdCard() { return true; }

Result fsFsCreateFile(FsFileSystem* fs, const char* path, s64 size, u32)
{
    FakeDisk* disk = GetDisk(fs);
    const std::string name = FakePath(path);
    if (!HasFolder(*disk, name.substr(0, name.rfind('/'))))
        return FakeNotFound;
    if (disk->Now.contains(name))
        return FakeExists;
    if (const Result rc = Change(disk, 0x1000); R_FAILED(rc))
        return rc;
    disk->Now[name] = std::string(size, 0);
    return 0;
}
Result fsFsDeleteFile(FsFileSystem* fs, const char* path)
{
    const auto entry = GetDisk(fs)->Now.find(FakePath(path));
    if (entry == GetDisk(fs)->Now.end() || !entry->second)
        return FakeNotFound;
    const Result rc = Change(GetDisk(fs), 0x1000);
    if (R_SUCCEEDED(rc))
        GetDisk(fs)->Now.erase(entry);
    return rc;
}
Result fsFsCreateDirectory(FsFileSystem* fs, const char* path)
{
    const std::string name = FakePath(path);
    if (!HasFolder(*GetDisk(fs), name.substr(0, name.rfind('/'))))
        return FakeNotFound;
    if (GetDisk(fs)->Now.contains(name))
        return FakeExists;
    const Result rc = Change(GetDisk(fs), 0x1000);
    if (R_SUCCEEDED(rc))
        GetDisk(fs)->Now[name] = std::nullopt;
    return rc;
}
// one after the other, so that it can be cut off in between
Result fsFsCleanDirectoryRecursively(FsFileSystem* fs, const char* path)
{
    const std::string folder = FakePath(path);
    if (!HasFolder(*GetDisk(fs), folder))
        return FakeNotFound;
    while (true)
    {
        Tree& now = GetDisk(fs)->Now;
        const auto last = std::find_if(now.rbegin(), now.rend(), [&](const auto& entry) { return IsBelow(entry.first, folder); });
        if (last == now.rend())
            return 0;
        if (const Result rc = Change(GetDisk(fs), 0x100); R_FAILED(rc))
            return rc;
        now.erase(std::next(last).base());
    }
}
Result fsFsDeleteDirectoryRecursively(FsFileSystem* fs, const char* path)
{
    Result rc = fsFsCleanDirectoryRecursively(fs, path);
    if (R_SUCCEEDED(rc))
        rc = Change(GetDisk(fs), 0x100);
    if (R_SUCCEEDED(rc))
        GetDisk(fs)->Now.erase(FakePath(path));
    return rc;
}
Result fsFsRenameDirectory(FsFileSystem* fs, const char* from, const char* to)
{
    const std::string source = FakePath(from), target = FakePath(to);
    Tree& now = GetDisk(fs)->Now;
    if (!now.contains(source))
        return FakeNotFound;
    if (now.contains(target))
        return FakeExists;
    if (const Result rc = Change(GetDisk(fs), 0x1000); R_FAILED(rc))
        return rc;
    Tree renamed;
    for (const auto& [path, data] : now)
        renamed[path == source || IsBelow(path, source) ? target + path.substr(source.size()) : path] = data;
    now = renamed;
    return 0;
}
Result fsFsOpenDirectory(FsFileSystem* fs, const char* path, u32, FsDir* out)
{
    const std::string folder = FakePath(path);
    if (!HasFolder(*GetDisk(fs), folder))
        return FakeNotFound;
    FakeDir* dir = new FakeDir{};
    for (const auto& [name, data] : GetDisk(fs)->Now)
        if (IsBelow(name, folder) && name.find('/', folder.size() + 1) == std::string::npos)
        {
            FsDirectoryEntry& entry = dir->Entries.emplace_back();
            strcpy(entry.name, name.c_str() + folder.size() + 1);
            entry.type = data ? FsDirEntryType_File : FsDirEntryType_Dir;
            entry.file_size = data ? data->size() : 0;
        }
    // the console doesn't sort them, and not the same everywhere
    if (GetDisk(fs)->IsSave)
        std::reverse(dir->Entries.begin(), dir->Entries.end());
    out->handle = dir;
    g_OpenFiles++;
    return 0;
}
Result fsDirRead(FsDir* d, s64* out_count, size_t max, FsDirectoryEntry* out)
{
    FakeDir* dir = (FakeDir*)d->handle;
    for (*out_count = 0; *out_count < (s64)max && dir->Next < dir->Entries.size(); (*out_count)++)
        out[*out_count] = dir->Entries[dir->Next++];
    return 0;
}
void fsDirClose(FsDir* d) { delete (FakeDir*)d->handle; g_OpenFiles--; }
Result fsFsOpenFile(FsFileSystem* fs, const char* path, u32 mode, FsFile* out)
{
    const auto entry = GetDisk(fs)->Now.find(FakePath(path));
    if (entry == GetDisk(fs)->Now.end() || !entry->second)
        return FakeNotFound;
    out->Fake = new FakeFile{ GetDisk(fs), entry->first, (mode & FsOpenMode_Write) != 0 };
    GetDisk(fs)->OpenForWriting += (mode & FsOpenMode_Write) != 0;
    g_OpenFiles++;
    return 0;
}
Result fsFileRead(FsFile* f, s64 offset, void* out, u64 size, u32, u64* out_read)
{
    const FakeFile& file = *(FakeFile*)f->Fake;
    const std::string& data = *file.Disk->Now[file.Path];
    *out_read = std::min<u64>(size, std::max<s64>((s64)data.size() - offset, 0));
    memcpy(out, data.data() + offset, *out_read);
    if (g_OnRead)
        g_OnRead();
    // only a game can start while something is read
    return g_AtStep == AtStep_GameStarts || g_AtStep == AtStep_Error ? Step() : 0;
}
Result fsFileWrite(FsFile* f, s64 offset, const void* data, u64 size, u32)
{
    const FakeFile& file = *(FakeFile*)f->Fake;
    if (const Result rc = Change(file.Disk, (size + 0x3FFF) / 0x4000 * 0x4000); R_FAILED(rc))
        return rc;
    std::string& to = *file.Disk->Now[file.Path];
    if (!file.Writes || offset + size > to.size())
        return FakeError;
    if (file.Disk->IsSave ? !g_LosesWrites : !g_LosesCardWrites)
        memcpy(to.data() + offset, data, size);
    return 0;
}
Result fsFileFlush(FsFile*) { return 0; }
void fsFileClose(FsFile* f)
{
    FakeFile* file = (FakeFile*)f->Fake;
    file->Disk->OpenForWriting -= file->Writes;
    delete file;
    g_OpenFiles--;
}
Result fsFsCommit(FsFileSystem* fs)
{
    FakeDisk* disk = GetDisk(fs);
    if (!disk->IsSave)
        return 0;
    if (disk->OpenForWriting != 0)
        return FakeError;
    if (const Result rc = Step(); R_FAILED(rc))
        return rc;
    g_HasUnmarkedCommit |= std::none_of(g_Sd.Now.begin(), g_Sd.Now.end(), [](const auto& entry) { return entry.first.ends_with("/restoring.txt"); });
    disk->Committed = disk->Now;
    disk->Changed = 0;
    disk->Commits++;
    return 0;
}
void fsFsClose(FsFileSystem* fs)
{
    FakeDisk* disk = GetDisk(fs);
    disk->Now = disk->Committed;
    disk->Changed = 0;
    disk->IsOpen = false;
}

// ---- saves

static Result OpenFakeSave(FsFileSystem* out, const FsSaveDataAttribute* attribute, bool is_read_only)
{
    for (FakeDisk& save : g_Saves)
    {
        const FsSaveDataInfo& info = save.Info;
        if (info.application_id != attribute->application_id || memcmp(&info.uid, &attribute->uid, sizeof(info.uid)) != 0 ||
            info.save_data_type != attribute->save_data_type || info.save_data_index != attribute->save_data_index)
            continue;
        if (save.IsOpen || g_InUse > 0)
        {
            g_InUse -= g_InUse > 0;
            return FakeInUse;
        }
        g_HasMisusedSave |= g_Program != 0 && (g_Program & 0x00FFFFFFFFFFF000) == (info.application_id & 0x00FFFFFFFFFFF000);
        save.IsOpen = true;
        save.IsReadOnly = is_read_only;
        out->Fake = &save;
        return 0;
    }
    return FakeNotFound;
}
Result fsOpenSaveDataFileSystem(FsFileSystem* out, FsSaveDataSpaceId, const FsSaveDataAttribute* attribute) { return OpenFakeSave(out, attribute, false); }
Result fsOpenReadOnlySaveDataFileSystem(FsFileSystem* out, FsSaveDataSpaceId, const FsSaveDataAttribute* attribute) { return OpenFakeSave(out, attribute, true); }
Result fsOpenSaveDataInfoReader(FsSaveDataInfoReader* out, FsSaveDataSpaceId) { out->Next = 0; return g_CantListSaves ? FakeError : 0; }
Result fsSaveDataInfoReaderRead(FsSaveDataInfoReader* reader, FsSaveDataInfo* out, size_t max, s64* out_count)
{
    for (*out_count = 0; *out_count < (s64)max && reader->Next < g_Saves.size(); (*out_count)++)
        out[*out_count] = g_Saves[reader->Next++].Info;
    return 0;
}
void fsSaveDataInfoReaderClose(FsSaveDataInfoReader*) {}
static FakeDisk* FindFakeSave(u64 save_id)
{
    for (FakeDisk& save : g_Saves)
        if (save.Info.save_data_id == save_id)
            return &save;
    return nullptr;
}
Result fsReadSaveDataFileSystemExtraDataBySaveDataSpaceId(void* out, size_t, FsSaveDataSpaceId, u64 id)
{
    FsSaveDataExtraData* data = (FsSaveDataExtraData*)out;
    data->data_size = FindFakeSave(id)->Space;
    data->journal_size = FindFakeSave(id)->Journal;
    return 0;
}
Result fsExtendSaveDataFileSystem(FsSaveDataSpaceId, u64 id, s64 data_size, s64 journal_size)
{
    FakeDisk* save = FindFakeSave(id);
    if (save->IsOpen)
        return FakeInUse;
    if (g_IsStorageFull)
        return MAKERESULT(2, 34);
    save->Space = data_size;
    save->Journal = journal_size;
    return 0;
}

static FakeDisk& AddSave(u64 id, u64 user, Tree files, u8 type = FsSaveDataType_Account)
{
    FakeDisk& save = g_Saves.emplace_back();
    save.IsSave = true;
    save.Info = { .save_data_id = g_Saves.size(), .save_data_type = type, .uid = { { user, user != 0 ? 5ul : 0ul } }, .application_id = id };
    save.Now = save.Committed = std::move(files);
    return save;
}

// ---- users, time and games

Result accountInitialize(AccountServiceType) { g_OpenAccounts++; return 0; }
void accountExit() { g_OpenAccounts--; }
static u64 g_AskedUser;
Result accountGetProfile(AccountProfile*, AccountUid uid) { g_AskedUser = uid.uid[0]; return 0; }
Result accountProfileGet(AccountProfile*, AccountUserData*, AccountProfileBase* base) { strcpy(base->nickname, g_AskedUser == 1 ? "Mia" : "Ben"); return 0; }
void accountProfileClose(AccountProfile*) {}
static int g_ClockFailures;
Result timeInitialize()
{
    if (g_ClockFailures > 0 && g_ClockFailures-- > 0)
        return 1;
    g_OpenClocks++;
    return 0;
}
void timeExit() { g_OpenClocks--; }
Result timeGetCurrentTime(TimeType, u64* out) { *out = g_Clock; return 0; }
Result timeToCalendarTimeWithMyRule(u64 seconds, TimeCalendarTime* out, TimeCalendarAdditionalInfo*)
{
    const time_t time = seconds;
    tm parts;
    gmtime_r(&time, &parts);
    *out = { (u16)(parts.tm_year + 1900), (u8)(parts.tm_mon + 1), (u8)parts.tm_mday, (u8)parts.tm_hour, (u8)parts.tm_min, (u8)parts.tm_sec };
    return 0;
}
u64 armGetSystemTick() { return g_Ns += 1000000; } // it goes on
u64 armTicksToNs(u64 tick) { return tick; }
void svcSleepThread(s64 ns) { g_Ns += ns; }
u64 FindRunningGame(u64*) { return g_UnknownTimes > 0 && g_UnknownTimes-- > 0 ? ~0ul : g_Program == ~0ul ? ~0ul : g_Program & ~0xFFFul; }
std::string GetGameName(u64 id) { return (id & 0xF0000) == 0x10000 ? "Pepper Rally" : (id & 0xF0000) == 0x20000 ? "Tales of\nUmberfall" : "Lantern Bay"; }
// with the folders that it's in
[[maybe_unused]] static void SetFile(const std::string& path, const std::string& text)
{
    for (size_t slash = path.find('/', 1); slash != std::string::npos; slash = path.find('/', slash + 1))
        g_Sd.Now[path.substr(0, slash)] = std::nullopt;
    g_Sd.Now[path] = text;
}
[[maybe_unused]] static void RemoveFiles(const std::string& folder) { std::erase_if(g_Sd.Now, [&](const auto& entry) { return entry.first == folder || IsBelow(entry.first, folder); }); }

Result threadCreate(Thread*, ThreadFunc, void*, void*, size_t, int, int) { return 0; }
Result threadStart(Thread*) { return 0; }
Result threadClose(Thread*) { return 0; }
static bool g_HasWaited; // without a limit
Result svcWaitSynchronizationSingle(Handle, u64 ns) { g_HasWaited = ns == ~0ul; return 0; }

// like the real one, but on the sd card above
bool Overlay_ReplaceFile(const char* path, const char* temporary, const void* data, size_t size)
{
    const std::string to = strchr(path, ':') + 1, from = strchr(temporary, ':') + 1;
    FsFileSystem* fs = fsdevGetDeviceFileSystem("sdmc");
    if (!HasFolder(g_Sd, to.substr(0, to.rfind('/'))))
        return false;
    if (!g_Sd.Now.contains(to) && g_Sd.Now.contains(from))
        g_Sd.Now[to] = std::exchange(g_Sd.Now[from], "");
    if (R_FAILED(Change(GetDisk(fs), 0)))
        return false;
    g_Sd.Now[from] = "";
    if (R_FAILED(Change(GetDisk(fs), 0)))
    {
        g_Sd.Now.erase(from);
        return false;
    }
    g_Sd.Now[from] = std::string((const char*)data, size);
    if (R_FAILED(Change(GetDisk(fs), 0)))
        return false;
    g_Sd.Now.erase(to);
    if (R_FAILED(Change(GetDisk(fs), 0)))
        return false;
    g_Sd.Now[to] = g_Sd.Now[from];
    g_Sd.Now.erase(from);
    return true;
}
