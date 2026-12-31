#include "files.h"
#include "nx2-imgui/overlay.h"
#include <algorithm>
#include <atomic>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include <time.h>
#include <vector>

static constexpr u64 UnknownTime = 315532800; // 1980, where the times of the sd card start

FsFileSystem* g_SdCard;

Result File::Open(const Path& path, u32 mode)
{
    const Result rc = fsFsOpenFile(g_SdCard, path.Real, mode, &Fs);
    m_IsOpen = R_SUCCEEDED(rc);
    return rc;
}

void File::Close()
{
    if (m_IsOpen)
        fsFileClose(&Fs);
    m_IsOpen = false;
}

// ---- paths

// adds the names in it, without those that only say where to go
static void AddNames(std::string_view text, std::vector<std::string_view>* out)
{
    while (!text.empty())
    {
        const std::string_view name = text.substr(0, text.find('/'));
        text.remove_prefix(std::min(name.size() + 1, text.size()));
        if (name == ".." && !out->empty())
            out->pop_back();
        else if (!name.empty() && name != "." && name != "..")
            out->push_back(name);
    }
}

bool MakePath(const std::string& root, const std::string& folder, const std::string& name, Path* out)
{
    // fs could take a backslash as a /
    if (name.find('\\') != std::string::npos)
        return false;
    std::vector<std::string_view> names;
    if (!name.starts_with('/'))
        AddNames(folder, &names);
    AddNames(name, &names);
    std::string shown;
    for (const std::string_view part : names)
        (shown += '/') += part;
    const std::string real = root == "/" ? shown : root + shown;
    if (real.size() >= sizeof(out->Real))
        return false;
    out->Shown = shown.empty() ? "/" : shown;
    memset(out->Real, 0, sizeof(out->Real));
    strcpy(out->Real, real.empty() ? "/" : real.c_str());
    return true;
}

Result GetType(const Path& path, FsDirEntryType* out) { return fsFsGetEntryType(g_SdCard, path.Real, out); }

Result ReadEntry(const Path& path, FsDirectoryEntry* out)
{
    *out = {};
    strcpy(out->name, path.Shown.c_str() + path.Shown.rfind('/') + 1);
    // it's nearly always a file, so ask what it is only if it can't be opened
    File file;
    const Result rc = file.Open(path, FsOpenMode_Read);
    if (R_SUCCEEDED(rc))
    {
        out->type = FsDirEntryType_File;
        return fsFileGetSize(&file.Fs, &out->file_size);
    }
    FsDirEntryType type;
    out->type = FsDirEntryType_Dir;
    return R_SUCCEEDED(GetType(path, &type)) && type == FsDirEntryType_Dir ? 0 : rc;
}

// ---- times

u64 GetLocalTime(const char* real_path)
{
    FsTimeStampRaw times;
    return R_SUCCEEDED(fsFsGetFileTimeStampRaw(g_SdCard, real_path, &times)) && times.is_valid ? times.modified : 0;
}

static std::string FormatTime(const char* format, u64 seconds)
{
    const time_t time = seconds;
    tm parts;
    char text[32];
    strftime(text, sizeof(text), format, gmtime_r(&time, &parts));
    return text;
}

std::string FormatTime(u64 utc) { return FormatTime("%Y%m%d%H%M%S", utc); }

TimeZone::~TimeZone()
{
    if (m_IsOpen)
        timeExit();
}

u64 TimeZone::GetUtc(u64 local)
{
    if (!m_WasOpened)
    {
        m_WasOpened = true;
        const Result rc = timeInitialize();
        m_IsOpen = R_SUCCEEDED(rc);
        static std::atomic<bool> was_logged; // programs can ask for thousands of times
        if (!m_IsOpen && !was_logged.exchange(true))
            Overlay_Log("can't use the clock, so files have no times: 0x%x", rc);
    }
    if (!m_IsOpen)
        return 0;
    // time zones only change at these, so files that were copied together need one call for all of them
    static constexpr u64 quarter = 15 * 60;
    if (local / quarter != m_Quarter)
    {
        m_Quarter = local / quarter;
        const time_t time = local;
        tm parts;
        gmtime_r(&time, &parts);
        TimeCalendarTime calendar = {};
        calendar.year = parts.tm_year + 1900;
        calendar.month = parts.tm_mon + 1;
        calendar.day = parts.tm_mday;
        calendar.hour = parts.tm_hour;
        calendar.minute = parts.tm_min;
        calendar.second = parts.tm_sec;
        u64 utc = 0;
        s32 count = 0; // none in the hour that is left out in spring
        m_IsKnown = R_SUCCEEDED(timeToPosixTimeWithMyRule(&calendar, &utc, 1, &count)) && count > 0;
        m_Difference = utc - local;
    }
    return m_IsKnown ? local + m_Difference : 0;
}

// ---- lists

std::string FormatFacts(const FsDirectoryEntry& entry, u64 utc)
{
    if (entry.type == FsDirEntryType_Dir)
        return "type=dir;";
    return "type=file;size=" + std::to_string(entry.file_size) + ';' + (utc != 0 ? "modify=" + FormatTime(utc) + ';' : "");
}

std::string FormatLine(ListFormat format, const FsDirectoryEntry& entry, u64 local_time, TimeZone& zone)
{
    const std::string name = std::string(entry.name) + "\r\n";
    if (format == ListFormat_Names)
        return name;
    if (format == ListFormat_Facts)
        return FormatFacts(entry, zone.GetUtc(local_time)) + ' ' + name;
    const std::string start = entry.type == FsDirEntryType_Dir ? "drwxr-xr-x 1 ftp ftp 0 " : "-rw-r--r-- 1 ftp ftp " + std::to_string(entry.file_size) + ' ';
    return start + FormatTime("%b %e  %Y", local_time != 0 ? local_time : UnknownTime) + ' ' + name;
}

// ---- errors

// 0 if it isn't from fs
static u32 GetFsError(Result rc) { return (rc & 0x1FF) == 2 ? rc >> 9 & 0x1FFF : 0; }

bool IsCardFull(Result rc) { return GetFsError(rc) >= 30 && GetFsError(rc) <= 45; }

std::string GetErrorText(Result rc)
{
    const u32 error = GetFsError(rc);
    if (error == 1)
        return "The file or folder doesn't exist";
    if (error == 2)
        return "The name is already in use";
    if (error == 7)
        return "It's in use by something else";
    if (error == 8)
        return "The folder isn't empty";
    if (IsCardFull(rc))
        return "The SD card is full";
    if (error >= 6002 && error <= 6029)
        return "That name can't be used";
    char text[48];
    snprintf(text, sizeof(text), "SD card error 0x%x", rc);
    return text;
}
