// lists folders of the pc like those of the sd card
#pragma once
#include <algorithm>
#include <dirent.h>
#include <errno.h>
#include <string>
#include <string.h>
#include <switch.h>
#include <sys/stat.h>
#include <vector>

struct OpenFolder { std::string Path; std::vector<std::string> Names; size_t Next; };

int fsdevTranslatePath(const char* path, FsFileSystem**, char* out)
{
    strcpy(out, path);
    return 0;
}

Result fsFsOpenDirectory(FsFileSystem*, const char* path, u32, FsDir* out)
{
    DIR* handle = opendir(path);
    if (handle == nullptr)
        return errno == ENOENT ? 0x202 : 1;
    std::vector<std::string> names;
    while (const dirent* entry = readdir(handle))
        names.push_back(entry->d_name);
    closedir(handle);
    // the order of readdir depends on the pc, and with it which files a test moves first
    std::sort(names.begin(), names.end());
    out->handle = new OpenFolder{ path, std::move(names), 0 };
    return 0;
}

Result fsDirRead(FsDir* d, s64* count, size_t max, FsDirectoryEntry* out)
{
    OpenFolder& folder = *(OpenFolder*)d->handle;
    *count = 0;
    while (*count < (s64)max && folder.Next < folder.Names.size())
    {
        const std::string& name = folder.Names[folder.Next++];
        struct stat info;
        if (name == "." || name == ".." || stat((folder.Path + "/" + name).c_str(), &info) != 0)
            continue;
        strcpy(out[*count].name, name.c_str());
        out[*count].type = S_ISDIR(info.st_mode) ? FsDirEntryType_Dir : FsDirEntryType_File;
        out[(*count)++].file_size = info.st_size;
    }
    return 0;
}

void fsDirClose(FsDir* d) { delete (OpenFolder*)d->handle; }
