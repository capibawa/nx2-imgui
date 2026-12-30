#include "game_counter.h"
#include "game_modules.h"

// a user can leave out a game with an exceptions.txt in it, see attach/README.md in kaihen
#define FOLDER "/config/nx2-imgui-fps/counter"
#define PATH   "sdmc:" FOLDER "/core.nso"

static GameCounterState g_State;
static Result           g_Error;

void GameCounter_Start(const CounterFile& file)
{
    if (g_State == GameCounterState_Added || g_State == GameCounterState_TooOld)
        return;
    static Service hen; // kaihen adds it for as long as this is open
    const Result rc = GameModules_Add(&hen, FOLDER);
    g_State = R_SUCCEEDED(rc) && GameModules_Write(PATH, file.Data, file.Size) ? GameCounterState_Added : rc == HenResult_UnknownCommand ? GameCounterState_TooOld : GameCounterState_Failed;
    g_Error = g_State == GameCounterState_Failed ? rc : 0;
    if (R_SUCCEEDED(rc) && g_State != GameCounterState_Added)
        serviceClose(&hen);
}

GameCounterState GameCounter_GetState() { return g_State; }
Result GameCounter_GetError() { return g_Error; }
