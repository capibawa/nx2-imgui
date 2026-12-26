// logs how long the game takes to open its files, and shows it in a window

#include "nx2-imgui/links.h"
#include "nx2-imgui/mod.h"
#include "nx2-imgui/overlay.h"

static Result OnOpenFile(void** out, const char* path, int mode);
static Link g_OpenFile = { "_ZN2nn2fs8OpenFileEPNS0_10FileHandleEPKci", (void*)OnOpenFile };

// the game calls it on many threads
static Result OnOpenFile(void** out, const char* path, int mode)
{
    const u64 start = armGetSystemTick();
    const Result rc = ((decltype(OnOpenFile)*)g_OpenFile.Original)(out, path, mode);
    const double ms = armTicksToNs(armGetSystemTick() - start) / 1e6;
    if (R_SUCCEEDED(rc))
        Overlay_Log("%6.2f ms  %s", ms, path);
    else
        Overlay_Log("can't open %s: 0x%x", path, rc);
    return rc;
}

static void DrawMenu() { Mod_ShowLogWindow(); }

int main()
{
    Links_Replace(&g_OpenFile, 1, false);
    if (g_OpenFile.Original == nullptr)
        Overlay_Log("the game doesn't open files in a known way");
    return Overlay_Run({ .Name = "nx2-imgui-log", .OnDrawMenu = DrawMenu });
}
