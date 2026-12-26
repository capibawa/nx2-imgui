// the sd card, without newlib and libounce's fs functions: those need data that the game's threads don't have
#pragma once
#include <initializer_list>
#include <switch.h>

struct Path
{
    char Text[FS_MAX_PATH] = {}; // fs reads all of it. empty if it's too long, which fs refuses

    // the parts together. sdmc: at the start can be left out
    Path(std::initializer_list<const char*> parts);
};

// not an error if it doesn't exist
Result Files_Delete(const Path& path);
// says what went wrong in the log
bool Files_Check(Result rc, const char* action, const Path& path);
