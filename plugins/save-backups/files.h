// the files of a save or of the sd card. fs has the same functions for both
#pragma once
#include <functional>
#include <string>
#include <switch.h>
#include <vector>

static constexpr Result FsNotFound = MAKERESULT(2, 1), FsExists = MAKERESULT(2, 2), FsInUse = MAKERESULT(2, 7);
static constexpr Result FilesStopped = MAKERESULT(Module_Libnx, 900); // can_go_on said no

// asked often while files are read or copied
using CanGoOn = std::function<bool()>;

// the hash is the same for the same names, folders and data, in any order
struct Contents
{
    u64 Hash, Size;
    u32 Files;

    bool operator==(const Contents&) const = default;
};

struct FileEntry
{
    std::string Name;
    bool        IsFolder;
    u64         Size;
};

bool   Files_IsCardFull(Result rc);
Result Files_List(FsFileSystem* fs, const std::string& folder, std::vector<FileEntry>* out);
Result Files_MakeFolder(FsFileSystem* fs, const std::string& path); // with those it's in. it can exist already
Result Files_RenameFolder(FsFileSystem* fs, const std::string& from, const std::string& to);
Result Files_RemoveFolder(FsFileSystem* fs, const std::string& path); // with all that is in it
Result Files_RemoveFile(FsFileSystem* fs, const std::string& path);
Result Files_ReadText(FsFileSystem* fs, const std::string& path, std::string* out); // of a small file

// a folder in one of them. the root is an empty path
struct Folder
{
    FsFileSystem* Fs;
    std::string   Path;
};

Result Files_ReadContents(const Folder& from, const CanGoOn& can_go_on, Contents* out);
// to has to be empty. out is what was copied
Result Files_Copy(const Folder& from, const Folder& to, const CanGoOn& can_go_on, Contents* out);
// replaces all of a save. it keeps nothing until it's committed, and has to be before more changes than fit into its journal.
// out_has_committed is true from the first time on, and then it doesn't stop anymore
Result Files_Restore(const Folder& from, FsFileSystem* save, u64 journal_size, const CanGoOn& can_go_on, Contents* out, bool* out_has_committed);
