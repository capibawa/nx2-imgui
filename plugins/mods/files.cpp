#include "files.h"
#include "nx2-imgui/overlay.h"
#include <algorithm>
#include <errno.h>
#include <iterator>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

bool LogFailure(const char* what, const std::string& path)
{
    const int error = errno;
    Overlay_Log("can't %s %s: 0x%x, %s", what, path.c_str(), fsdevGetLastResult(), strerror(error));
    return false;
}

bool Commit()
{
    const Result rc = fsdevCommitDevice("sdmc");
    if (R_FAILED(rc))
        Overlay_Log("can't save to the sd card: 0x%x", rc);
    return R_SUCCEEDED(rc);
}

EntryType GetType(const std::string& path, u64* size)
{
    struct stat info;
    if (stat(path.c_str(), &info) == 0)
    {
        if (size != nullptr)
            *size = info.st_size;
        return S_ISDIR(info.st_mode) ? Entry_Folder : Entry_File;
    }
    if (errno == ENOENT || errno == ENOTDIR)
        return Entry_None;
    LogFailure("read", path);
    return Entry_Unreadable;
}

// readdir doesn't give the sizes, and asking for each file is very slow in folders with thousands of them
bool ReadFolder(const std::string& path, const std::function<void(const FsDirectoryEntry&)>& use)
{
    static constexpr Result not_found = 0x202;
    static constexpr s64 max_read = 32;
    const auto fail = [&](Result rc)
    {
        Overlay_Log("can't read %s: 0x%x", path.c_str(), rc);
        return false;
    };
    FsFileSystem* fs = nullptr;
    char fs_path[FS_MAX_PATH];
    if (fsdevTranslatePath(path.c_str(), &fs, fs_path) != 0)
        return LogFailure("read", path);
    FsDir folder;
    Result rc = fsFsOpenDirectory(fs, fs_path, FsDirOpenMode_ReadDirs | FsDirOpenMode_ReadFiles, &folder);
    if (R_FAILED(rc))
        return rc == not_found || fail(rc);
    std::vector<FsDirectoryEntry> entries(max_read);
    s64 count = 0;
    do
    {
        rc = fsDirRead(&folder, &count, max_read, entries.data());
        for (s64 i = 0; R_SUCCEEDED(rc) && i < count; i++)
            use(entries[i]);
    }
    while (R_SUCCEEDED(rc) && count > 0);
    fsDirClose(&folder);
    return R_SUCCEEDED(rc) || fail(rc);
}

bool ReadFolder(const std::string& path, std::vector<Entry>* out)
{
    out->clear();
    return ReadFolder(path, [&](const FsDirectoryEntry& entry) { out->push_back({ entry.name, entry.type == FsDirEntryType_Dir, (u64)entry.file_size }); });
}

bool IsIgnored(const std::string& name) { return name.starts_with("._") || name == ".DS_Store"; }

bool MakeFolder(const std::string& path)
{
    return mkdir(path.c_str(), 0777) == 0 || errno == EEXIST || LogFailure("make", path);
}

bool Remove(const std::string& path) { return remove(path.c_str()) == 0 || errno == ENOENT || LogFailure("remove", path); }
bool Rename(const std::string& from, const std::string& to) { return rename(from.c_str(), to.c_str()) == 0 || LogFailure("move", from); }

bool MoveInto(const std::string& from, const std::string& to, bool keeps_existing, const std::function<bool()>& can_go_on)
{
    const EntryType target = GetType(to);
    if (target == Entry_None)
        return can_go_on() && Rename(from, to);
    const EntryType type = GetType(from);
    if (type == Entry_Folder && target == Entry_Folder)
    {
        std::vector<std::string> names;
        if (!ReadFolder(from, [&](const FsDirectoryEntry& entry) { names.push_back(entry.name); }))
            return false;
        for (const std::string& name : names)
            if (!MoveInto(from + "/" + name, to + "/" + name, keeps_existing, can_go_on))
                return false;
        return rmdir(from.c_str()) == 0 || LogFailure("remove", from);
    }
    if (type != Entry_File || target != Entry_File)
    {
        Overlay_Log("can't move %s, only one of them is a folder: %s", from.c_str(), to.c_str());
        return false;
    }
    return can_go_on() && (keeps_existing ? Remove(from) : Remove(to) && Rename(from, to));
}

bool HasSameContent(const std::string& a, const std::string& b)
{
    char parts[2][4096];
    FILE* files[2] = { fopen(a.c_str(), "rb"), fopen(b.c_str(), "rb") };
    bool is_same = files[0] != nullptr && files[1] != nullptr;
    if (!is_same)
        LogFailure("read", files[0] == nullptr ? a : b);
    for (size_t size = 1; is_same && size != 0;)
    {
        size = fread(parts[0], 1, sizeof(parts[0]), files[0]);
        is_same = fread(parts[1], 1, sizeof(parts[1]), files[1]) == size && memcmp(parts[0], parts[1], size) == 0;
        if (ferror(files[0]) || ferror(files[1]))
            is_same = LogFailure("read", ferror(files[0]) ? a : b);
    }
    for (FILE* file : files)
        if (file != nullptr)
            fclose(file);
    return is_same;
}

bool CopyFile(const std::string& from, const std::string& to)
{
    const std::string temporary = to + ".tmp";
    FILE* in = fopen(from.c_str(), "rb");
    if (in == nullptr)
        return LogFailure("read", from);
    FILE* out = fopen(temporary.c_str(), "wb");
    bool ok = out != nullptr;
    char part[4096];
    for (size_t size = 1; ok && size != 0;)
    {
        size = fread(part, 1, sizeof(part), in);
        ok = !ferror(in) && fwrite(part, 1, size, out) == size;
    }
    ok = ok && fflush(out) == 0 && fsync(fileno(out)) == 0;
    ok = (out == nullptr || fclose(out) == 0) && ok;
    if (!ok)
        LogFailure("copy", from);
    fclose(in);
    if (ok && Commit() && (GetType(to) == Entry_None || Remove(to)) && Rename(temporary, to))
        return true;
    remove(temporary.c_str());
    return false;
}

bool ReadLines(const std::string& path, const std::function<void(char*)>& use, bool skips_unfinished)
{
    FILE* f = fopen(path.c_str(), "r");
    // it's still there if writing was cut off
    if (f == nullptr && errno == ENOENT)
        f = fopen((path + ".tmp").c_str(), "r");
    if (f == nullptr)
        return errno == ENOENT || LogFailure("read", path);
    char line[1024];
    while (fgets(line, sizeof(line), f) != nullptr)
    {
        if (skips_unfinished && strchr(line, '\n') == nullptr)
            continue;
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] != 0)
            use(line);
    }
    const bool ok = !ferror(f) || LogFailure("read", path);
    fclose(f);
    return ok;
}

bool ReadLines(const std::string& path, std::vector<std::string>* out)
{
    out->clear();
    return ReadLines(path, [&](char* line) { out->push_back(line); });
}

bool WriteLines(const std::string& path, const std::vector<std::string>& lines)
{
    std::string text;
    for (const std::string& line : lines)
        text += line + "\n";
    return Overlay_ReplaceFile(path.c_str(), (path + ".tmp").c_str(), text.data(), text.size());
}

u64 HashPath(const char* path)
{
    u64 hash = 0xcbf29ce484222325;
    for (; *path != 0; path++)
    {
        // the sd card doesn't tell them apart either
        const char c = *path >= 'A' && *path <= 'Z' ? *path + 'a' - 'A' : *path;
        hash = (hash ^ (u8)c) * 0x100000001b3;
    }
    return hash;
}

void Sort(PathHashes* hashes)
{
    std::sort(hashes->begin(), hashes->end());
    hashes->erase(std::unique(hashes->begin(), hashes->end()), hashes->end());
}

bool Contains(const PathHashes& hashes, u64 hash) { return std::binary_search(hashes.begin(), hashes.end(), hash); }
bool Contains(const PathHashes& hashes, const std::string& path) { return Contains(hashes, HashPath(path.c_str())); }

PathHashes Join(const PathHashes& a, const PathHashes& b)
{
    PathHashes out;
    std::set_union(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out));
    return out;
}

PathHashes GetCommon(const PathHashes& a, const PathHashes& b)
{
    PathHashes out;
    std::set_intersection(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out));
    return out;
}

// like GetCommon().size(), but fast enough for the details page, which calls it for all mods in each frame
size_t CountCommon(const PathHashes& a, const PathHashes& b, size_t limit)
{
    size_t count = 0;
    auto left = a.begin(), right = b.begin();
    while (left != a.end() && right != b.end() && count < limit)
    {
        if (*left < *right)
            ++left;
        else if (*right < *left)
            ++right;
        else
        {
            ++count;
            ++left;
            ++right;
        }
    }
    return count;
}

PathHashes GetWithout(const PathHashes& a, const PathHashes& b)
{
    PathHashes out;
    std::set_difference(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out));
    return out;
}
