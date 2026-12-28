// folders, files and lists on the sd card. everything here logs what fails
#pragma once
#include <algorithm>
#include <functional>
#include <string>
#include <switch.h>
#include <vector>

// of the path in the game's folder. a mod can have more files than their paths fit into memory
using PathHashes = std::vector<u64>; // sorted

// what kaihen looks for in a game's folder
static constexpr const char* Roots[] = { "romfs", "exefs", "romfs.bin", "romfs.replace", "exefs.nsp" };

enum EntryType
{
    Entry_None,
    Entry_File,
    Entry_Folder,
    Entry_Unreadable,
};

struct Entry
{
    std::string Name;
    bool        IsFolder;
    u64         Size; // of a file
};

bool      LogFailure(const char* what, const std::string& path); // false
bool      Commit();
EntryType GetType(const std::string& path, u64* size = nullptr);
// a folder that isn't there is empty. use is called for each entry, because a list of thousands takes megabytes
bool      ReadFolder(const std::string& path, const std::function<void(const FsDirectoryEntry&)>& use);
bool      ReadFolder(const std::string& path, std::vector<Entry>* out);
// a mac puts these everywhere, so two mods can both have them
bool      IsIgnored(const std::string& name);
bool      MakeFolder(const std::string& path);
bool      Remove(const std::string& path);
bool      Rename(const std::string& from, const std::string& to);
// a whole folder at once if it can. if a file is in both, only one of them is left.
// can_go_on is asked before each change, and if it says no the rest stays where it is
bool      MoveInto(const std::string& from, const std::string& to, bool keeps_existing, const std::function<bool()>& can_go_on);
bool      HasSameContent(const std::string& a, const std::string& b); // false too if one can't be read
// what is there stays until all of it is written
bool      CopyFile(const std::string& from, const std::string& to);
// none if there is no file. skips_unfinished is for a last line without its end
bool      ReadLines(const std::string& path, const std::function<void(char*)>& use, bool skips_unfinished = false);
bool      ReadLines(const std::string& path, std::vector<std::string>* out);
// what is there stays until all of them are written, even if the power goes out
bool      WriteLines(const std::string& path, const std::vector<std::string>& lines);

u64        HashPath(const char* path);
void       Sort(PathHashes* hashes);
bool       Contains(const PathHashes& hashes, u64 hash);
bool       Contains(const PathHashes& hashes, const std::string& path);
PathHashes Join(const PathHashes& a, const PathHashes& b);
PathHashes GetCommon(const PathHashes& a, const PathHashes& b);
size_t     CountCommon(const PathHashes& a, const PathHashes& b, size_t limit = SIZE_MAX);
inline bool HasCommon(const PathHashes& a, const PathHashes& b) { return CountCommon(a, b, 1) != 0; }
PathHashes GetWithout(const PathHashes& a, const PathHashes& b);

template<typename F> static bool WalkFolder(const std::string& base, const std::string& path, F&& use)
{
    std::vector<std::string> folders;
    const bool ok = ReadFolder(base + "/" + path, [&](const FsDirectoryEntry& entry)
    {
        if (entry.type == FsDirEntryType_Dir)
            folders.push_back(entry.name);
        else if (!IsIgnored(entry.name))
            use(path + "/" + entry.name, (u64)entry.file_size);
    });
    return ok && std::all_of(folders.begin(), folders.end(), [&](const std::string& name) { return WalkFolder(base, path + "/" + name, use); });
}

// calls use for each file that kaihen would, with its path in the folder and its size
template<typename F> static bool WalkFiles(const std::string& base, F&& use)
{
    for (const char* root : Roots)
    {
        u64 size = 0;
        const EntryType type = GetType(base + "/" + root, &size);
        if (type == Entry_File)
            use(std::string(root), size);
        else if (type == Entry_Unreadable || (type == Entry_Folder && !WalkFolder(base, root, use)))
            return false;
    }
    return true;
}
