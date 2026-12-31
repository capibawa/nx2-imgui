#include "log.h"
#include "nx2-imgui/overlay.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static bool GetPaths(char (&path)[128], char (&temporary)[128])
{
    return Log_GetPath(path, sizeof(path), "sdmc:/config/%s/config.ini") && Log_GetPath(temporary, sizeof(temporary), "sdmc:/config/%s/config.ini.tmp");
}

static bool g_CanSave = true; // not after they couldn't be loaded

static bool Load(char* out, size_t size)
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
        const size_t length = fread(out, 1, size - 1, f);
        out[length] = 0;
        ok = fgetc(f) == EOF && !ferror(f) && !memchr(out, 0, length);
        ok = fclose(f) == 0 && ok;
    }
    if (!ok)
    {
        out[0] = 0;
        Overlay_Log("can't read %s, so changes won't be saved", path);
    }
    return ok;
}

bool Overlay_LoadSettings(char* out, size_t size) { return g_CanSave = size > 0 && Load(out, size); }

bool Overlay_SaveSettings(const char* text)
{
    char folder[128], path[128], temporary[128];
    if (!g_CanSave || !GetPaths(path, temporary) || !Log_GetPath(folder, sizeof(folder), "sdmc:/config/%s"))
        return false;
    // if this fails, opening the file does too
    mkdir("sdmc:/config", 0777);
    mkdir(folder, 0777);
    return Overlay_ReplaceFile(path, temporary, text, strlen(text));
}
