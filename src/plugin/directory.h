#pragma once
#include <dirent.h>
#include <errno.h>

// readdir also sets ENOENT at the end of a folder. from opendir, it means that there's no folder
template<typename F> int ListDirectory(const char* path, F&& visit)
{
    DIR* dir = opendir(path);
    if (!dir)
        return errno;
    errno = 0;
    while (const dirent* entry = readdir(dir))
    {
        visit(*entry);
        errno = 0;
    }
    int error = errno == ENOENT ? 0 : errno;
    if (closedir(dir) != 0 && !error)
        error = errno;
    return error;
}
