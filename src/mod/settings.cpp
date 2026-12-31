#include "../common/draw.h"
#include "files.h"
#include "nx2-imgui/mod.h"
#include <string.h>

static bool Open()
{
    if (g_Overlay.Info.Name != nullptr)
        return Overlay_OpenSdCard();
    Overlay_Log("settings need the Name in OverlayInfo");
    return false;
}

static Path GetPath(const char* end) { return Path({ "/config/", g_Overlay.Info.Name, end }); }

static bool g_CanSave = true; // not after they couldn't be loaded

static bool Load(char* out, size_t size)
{
    out[0] = 0;
    if (!Open())
        return false;
    const Path path = GetPath("/config.ini");
    u64 file_size = 0;
    Result rc = Mod_ReadFile(path.Text, out, size - 1, &file_size);
    // it's still there if saving was cut off
    if (rc == Mod_FileNotFound)
        rc = Mod_ReadFile(GetPath("/config.ini.tmp").Text, out, size - 1, &file_size);
    if (rc == Mod_FileNotFound)
        return true;
    if (R_SUCCEEDED(rc) && file_size >= size)
        rc = MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    if (R_SUCCEEDED(rc) && memchr(out, 0, file_size))
    {
        out[0] = 0;
        Overlay_Log("invalid text in %s, so changes won't be saved", path.Text);
        return false;
    }
    out[R_SUCCEEDED(rc) ? file_size : 0] = 0;
    return Files_Check(rc, "read", path);
}

bool Overlay_LoadSettings(char* out, size_t size) { return g_CanSave = size > 0 && Load(out, size); }

bool Overlay_SaveSettings(const char* text)
{
    return g_CanSave && Open() && Overlay_ReplaceFile(GetPath("/config.ini").Text, GetPath("/config.ini.tmp").Text, text, strlen(text));
}
