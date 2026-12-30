// has kaihen add modules to games when they start, which it can since 1.0.0. see attach/README.md in kaihen for the files in a folder
#pragma once
#include "../common/hen.h"
#include "../common/link.h"
#include "nx2-imgui/overlay.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <vector>

// for as long as hen is open. closes it again if it fails, with HenResult_UnknownCommand if kaihen is too old.
// the folder starts with /, and kaihen reads it each time a game starts
inline Result GameModules_Add(Service* hen, const char* path)
{
    Result rc = Link_OpenHen(hen);
    if (R_FAILED(rc))
        return rc;
    HenGameModuleFolder folder = {};
    snprintf(folder.path, sizeof(folder.path), "%s", path);
    rc = henAddGameModules(hen, &folder);
    if (R_FAILED(rc))
        serviceClose(hen);
    return rc;
}

inline bool GameModules_IsWritten(const char* path, const void* data, size_t size)
{
    FILE* f = fopen(path, "rb");
    if (f == nullptr)
        return false;
    std::vector<u8> found(size + 1); // or a longer one would look the same
    const size_t found_size = fread(found.data(), 1, found.size(), f);
    fclose(f);
    return found_size == size && memcmp(found.data(), data, size) == 0;
}

// creates the folders too. does nothing if the file is there already
inline bool GameModules_Write(const std::string& path, const void* data, size_t size)
{
    if (!Overlay_OpenSdCard())
        return false;
    if (GameModules_IsWritten(path.c_str(), data, size))
        return true;
    for (size_t end = path.find('/', strlen("sdmc:/")); end != path.npos; end = path.find('/', end + 1))
    {
        const std::string folder = path.substr(0, end);
        if (mkdir(folder.c_str(), 0777) != 0 && errno != EEXIST)
        {
            Overlay_Log("can't create %s: errno %d", folder.c_str(), errno);
            return false;
        }
    }
    return Overlay_ReplaceFile(path.c_str(), (path + ".tmp").c_str(), data, size);
}
