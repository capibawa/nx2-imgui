#include "log.h"
#include "overlay.h"
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static bool GetPaths(char (&path)[128], char (&temporary)[128])
{
    return Log_GetPath(path, sizeof(path), "sdmc:/config/%s/config.ini") && Log_GetPath(temporary, sizeof(temporary), "sdmc:/config/%s/config.ini.tmp");
}

bool Overlay_LoadSettings(char* out, size_t size)
{
    char path[128], temporary[128];
    out[0] = 0;
    if (!GetPaths(path, temporary))
        return false;
    FILE* f = fopen(path, "r");
    // it's still there if saving was cut off
    if (f == nullptr && errno == ENOENT)
        f = fopen(temporary, "r");
    if (f == nullptr && errno == ENOENT)
        return true;
    bool ok = f != nullptr;
    if (ok)
    {
        out[fread(out, 1, size - 1, f)] = 0;
        ok = fgetc(f) == EOF && !ferror(f);
        fclose(f);
    }
    if (!ok)
    {
        out[0] = 0;
        Overlay_Log("can't read %s, changes won't be saved", path);
    }
    return ok;
}

bool Overlay_SaveSettings(const char* text)
{
    char folder[128], path[128], temporary[128];
    if (!GetPaths(path, temporary) || !Log_GetPath(folder, sizeof(folder), "sdmc:/config/%s"))
        return false;
    // if this fails, opening the file does too
    mkdir("sdmc:/config", 0777);
    mkdir(folder, 0777);
    FILE* f = fopen(temporary, "w");
    bool ok = f != nullptr && fputs(text, f) >= 0 && fflush(f) == 0 && fsync(fileno(f)) == 0;
    if (f != nullptr)
        ok = fclose(f) == 0 && ok;
    // renaming can't replace a file on the sd card
    ok = ok && (remove(path) == 0 || errno == ENOENT) && rename(temporary, path) == 0;
    if (!ok)
        Overlay_Log("can't write %s", path);
    return ok;
}
