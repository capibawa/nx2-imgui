// lists folders of the pc like those of the sd card
#pragma once
#include <dirent.h>
#include <errno.h>
#include <string>
#include <string.h>
#include <switch.h>
#include <sys/stat.h>

struct OpenFolder { DIR* Handle; std::string Path; };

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
    out->handle = new OpenFolder{ handle, path };
    return 0;
}

Result fsDirRead(FsDir* d, s64* count, size_t max, FsDirectoryEntry* out)
{
    const OpenFolder& folder = *(OpenFolder*)d->handle;
    *count = 0;
    while (*count < (s64)max)
    {
        const dirent* entry = readdir(folder.Handle);
        if (entry == nullptr)
            return 0;
        struct stat info;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 || stat((folder.Path + "/" + entry->d_name).c_str(), &info) != 0)
            continue;
        strcpy(out[*count].name, entry->d_name);
        out[*count].type = S_ISDIR(info.st_mode) ? FsDirEntryType_Dir : FsDirEntryType_File;
        out[(*count)++].file_size = info.st_size;
    }
    return 0;
}

void fsDirClose(FsDir* d)
{
    closedir(((OpenFolder*)d->handle)->Handle);
    delete (OpenFolder*)d->handle;
}
