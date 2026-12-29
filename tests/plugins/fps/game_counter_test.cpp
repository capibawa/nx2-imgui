// has a fake kaihen add the counter to games

#include "../../../plugins/fps/game_counter.cpp"
#include "../../check.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string>
#include <unistd.h>

static Result      g_OpenResult, g_AddResult;
static int         g_Sessions, g_Writes;
static bool        g_CanWrite = true;
static std::string g_Folder, g_Log;

Result Link_OpenHen(Service*) { g_Sessions += R_SUCCEEDED(g_OpenResult); return g_OpenResult; }
void serviceClose(Service*) { g_Sessions--; }
Result serviceDispatchImpl(Service*, u32 id, const void* in, size_t in_size, void*, size_t, ServiceDispatchParams)
{
    g_Folder = id == 28 && in_size == 64 ? (const char*)in : "";
    return g_AddResult;
}
bool Overlay_OpenSdCard() { return true; }
bool Overlay_ReplaceFile(const char* path, const char*, const void* data, size_t size)
{
    g_Writes++;
    FILE* f = g_CanWrite ? fopen(path, "wb") : nullptr;
    return f != nullptr && fwrite(data, 1, size, f) == size && fclose(f) == 0;
}
void Overlay_Log(const char* fmt, ...)
{
    char line[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    g_Log += line;
}

// as if the plugin was restarted
static GameCounterState Start(const char* data)
{
    g_State = GameCounterState_Off;
    g_Sessions = g_Writes = 0;
    g_Log.clear();
    GameCounter_Start({ (const u8*)data, strlen(data) });
    return GameCounter_GetState();
}

static std::string Read()
{
    char text[64] = "";
    if (FILE* f = fopen(PATH, "rb"))
    {
        text[fread(text, 1, sizeof(text) - 1, f)] = 0;
        fclose(f);
    }
    return text;
}

int main()
{
    char folder[] = "/tmp/game_counter_test.XXXXXX";
    if (mkdtemp(folder) == nullptr || chdir(folder) != 0 || mkdir("sdmc:", 0700) != 0)
        return 1;
    g_AddResult = HenResult_UnknownCommand;
    Check(Start("one") == GameCounterState_BuiltIn && g_Sessions == 0 && g_Log.empty() && access("sdmc:/config", F_OK) != 0, "an older kaihen is left alone, and nothing is written");
    g_AddResult = 0;
    Check(Start("one") == GameCounterState_Added && g_Folder == "/config/nx2-imgui-fps/counter" && Read() == "one", "a newer one gets the folder with the counter");
    Check(g_Sessions == 1, "and the session stays open, or it would take it back");
    GameCounter_Start({ (const u8*)"two", 3 });
    Check(g_Sessions == 1 && Read() == "one", "it's only started once");
    Check(Start("one") == GameCounterState_Added && g_Writes == 0, "the same file isn't written again");
    Check(Start("on") == GameCounterState_Added && Read() == "on" && Start("three") == GameCounterState_Added && Read() == "three", "one of another version is replaced");
    g_CanWrite = false;
    Check(Start("four") == GameCounterState_Failed && g_Sessions == 0, "without the new file, games don't get an old one");
    g_CanWrite = true;
    g_AddResult = 0x123;
    Check(Start("three") == GameCounterState_Failed && g_Sessions == 0 && g_Log.find("0x123") != std::string::npos, "if kaihen refuses it, the log says why");
    g_AddResult = 0;
    g_OpenResult = 0x456;
    Check(Start("three") == GameCounterState_Failed && g_Sessions == 0 && g_Log.find("0x456") != std::string::npos, "also if it can't be asked");
    return CheckResult();
}
