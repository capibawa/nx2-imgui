#include "game_counter.h"
#include "hen.h"
#include "link.h"
#include "nx2-imgui/overlay.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <vector>

// a user can leave out a game with an exceptions.txt in it, see attach/README.md in kaihen
#define FOLDER "/config/nx2-imgui-fps/counter"
#define PATH   "sdmc:" FOLDER "/core.nso"

static GameCounterState g_State;
static Result           g_Error;

static bool IsWritten(const CounterFile& file)
{
    FILE* f = fopen(PATH, "rb");
    if (f == nullptr)
        return false;
    std::vector<u8> data(file.Size + 1); // or a longer one would look the same
    const size_t size = fread(data.data(), 1, data.size(), f);
    fclose(f);
    return size == file.Size && memcmp(data.data(), file.Data, size) == 0;
}

static bool Write(const CounterFile& file)
{
    if (!Overlay_OpenSdCard())
        return false;
    if (IsWritten(file))
        return true;
    for (const char* folder : { "sdmc:/config", "sdmc:/config/nx2-imgui-fps", "sdmc:" FOLDER })
        if (mkdir(folder, 0777) != 0 && errno != EEXIST)
        {
            Overlay_Log("can't create %s: errno %d", folder, errno);
            return false;
        }
    return Overlay_ReplaceFile(PATH, PATH ".tmp", file.Data, file.Size);
}

void GameCounter_Start(const CounterFile& file)
{
    if (g_State == GameCounterState_Added || g_State == GameCounterState_TooOld)
        return;
    static Service hen; // kaihen adds it for as long as this is open
    Result rc = Link_OpenHen(&hen);
    const bool is_open = R_SUCCEEDED(rc);
    if (is_open)
    {
        static constexpr HenGameModuleFolder folder = { FOLDER };
        rc = henAddGameModules(&hen, &folder);
    }
    g_State = R_SUCCEEDED(rc) && Write(file) ? GameCounterState_Added : rc == HenResult_UnknownCommand ? GameCounterState_TooOld : GameCounterState_Failed;
    g_Error = g_State == GameCounterState_Failed ? rc : 0;
    if (is_open && g_State != GameCounterState_Added)
        serviceClose(&hen);
}

GameCounterState GameCounter_GetState() { return g_State; }
Result GameCounter_GetError() { return g_Error; }
