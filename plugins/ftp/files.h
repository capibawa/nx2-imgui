// paths, times and errors of the sd card
#pragma once
#include <string>
#include <switch.h>

static constexpr Result FsNotFound = MAKERESULT(2, 1), FsExists = MAKERESULT(2, 2);

struct Path
{
    std::string Shown;                 // to the client. "/" is the folder that it can't leave
    char        Real[FS_MAX_PATH];     // fs always reads all of it, so the rest is 0
};

enum ListFormat
{
    ListFormat_Unix,  // LIST
    ListFormat_Facts, // MLSD
    ListFormat_Names, // NLST
};

extern FsFileSystem* g_SdCard;

// a file that is closed when this goes out of scope
class File
{
public:
    File() = default;
    File(const File&) = delete;
    ~File() { Close(); }

    Result Open(const Path& path, u32 mode);
    void   Close();
    FsFile Fs; // only while it's open

private:
    bool m_IsOpen = false;
};

// the console only says how far one local time is from utc. don't keep it longer than for one reply: with the clock open in
// two plugins, hbmenu couldn't open it anymore
class TimeZone
{
public:
    TimeZone() = default;
    TimeZone(const TimeZone&) = delete;
    ~TimeZone();
    // both count seconds since 1970. 0 if it isn't known
    u64 GetUtc(u64 local);

private:
    bool m_WasOpened = false, m_IsOpen = false;
    u64  m_Quarter = 0; // of an hour, that the rest is for
    u64  m_Difference = 0;
    bool m_IsKnown = false;
};

// name starts at the folder, unless it starts with a /. false if fs can't have such a path
bool        MakePath(const std::string& root, const std::string& folder, const std::string& name, Path* out);
Result      GetType(const Path& path, FsDirEntryType* out);
// the name, the type, and the size of a file
Result      ReadEntry(const Path& path, FsDirectoryEntry* out);
// of a file, in local time. 0 if it isn't known
u64         GetLocalTime(const char* real_path);

// "type=file;size=1;modify=20261224140000;"
std::string FormatFacts(const FsDirectoryEntry& entry, u64 utc);
std::string FormatLine(ListFormat format, const FsDirectoryEntry& entry, u64 local_time, TimeZone& zone);
std::string FormatTime(u64 utc);

bool        IsCardFull(Result rc);
std::string GetErrorText(Result rc);
