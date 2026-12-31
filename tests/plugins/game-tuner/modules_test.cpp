// has a fake kaihen add the module to games, with the files in a temporary folder

#include "../../../plugins/game-tuner/modules.cpp"
#include "../../check.h"
#include <stdlib.h>

static Result      g_OpenResult, g_AddResult;
static int         g_Sessions, g_SdCardOpens, g_Logs;
static bool        g_CanWrite = true;
static std::string g_Folder;

Result Link_OpenHen(Service*) { g_Sessions += R_SUCCEEDED(g_OpenResult); return g_OpenResult; }
void serviceClose(Service*) { g_Sessions--; }
Result henAddGameModules(Service*, const HenGameModuleFolder* folder) { g_Folder = folder->path; return g_AddResult; }
Result fsdevCommitDevice(const char*) { return 0; }
Result fsdevGetLastResult() { return 0; }
bool Overlay_OpenSdCard() { g_SdCardOpens++; return true; }
bool Overlay_ReplaceFile(const char* path, const char*, const void* data, size_t size)
{
    FILE* f = g_CanWrite ? fopen(path, "wb") : nullptr;
    return f != nullptr && fwrite(data, 1, size, f) == size && fclose(f) == 0;
}
void Overlay_Log(const char*, ...) { g_Logs++; }

static ModuleFile Make(const char* text) { return { (const u8*)text, strlen(text) }; }

static Result Restart(const char* text)
{
    g_IsAdded = false;
    g_Error = 0;
    g_Sessions = 0;
    Modules_Start(Make(text));
    return Modules_GetError();
}

static std::string Read(const char* game)
{
    char text[64] = "";
    if (FILE* f = fopen((std::string("sdmc:/config/nx2-imgui-game-tuner/games/plugins/") + game + "/game-tuner.nso").c_str(), "rb"))
    {
        text[fread(text, 1, sizeof(text) - 1, f)] = 0;
        fclose(f);
    }
    return text;
}

int main()
{
    char folder[] = "/tmp/modules_test.XXXXXX";
    if (mkdtemp(folder) == nullptr || chdir(folder) != 0 || mkdir("sdmc:", 0700) != 0)
        return 1;
    static constexpr u64 game = 0x0400f2c0115b6123, other = 0x0100000000010000;
    static constexpr char game_name[] = "0400f2c0115b6000", other_name[] = "0100000000010000";

    g_AddResult = HenResult_UnknownCommand;
    Check(Restart("one") == HenResult_UnknownCommand && g_Sessions == 0 && g_SdCardOpens == 0, "an older kaihen is left alone, without using the sd card");
    g_AddResult = 0x123;
    Check(Restart("one") == 0x123 && g_Sessions == 0, "there's an error if kaihen refuses it");
    g_AddResult = 0;
    Modules_Start(Make("one"));
    Check(Modules_GetError() == 0 && g_Sessions == 1 && g_Folder == "/config/nx2-imgui-game-tuner/games", "it can be tried again, and the session stays open");
    Modules_Start(Make("one"));
    Check(g_Sessions == 1 && g_Logs == 0, "it's only added once, and no games are no problem");

    Check(!Modules_IsOn(game) && Modules_SetOn(game, true, Make("one")) && Modules_IsOn(game) && Read(game_name) == "one", "a game gets its own copy, in the folder that kaihen looks for");
    Check(!Modules_IsOn(other) && Read(other_name).empty(), "but no other game");
    Check(Modules_SetOn(other, true, Make("one")) && Modules_SetOn(other, false, Make("one")) && !Modules_IsOn(other) && Modules_IsOn(game), "it can be turned off again for one game");
    Check(Modules_SetOn(other, false, Make("one")), "also if it's off already");
    Check(Restart("three") == 0 && Read(game_name) == "three" && !Modules_IsOn(other), "a new version replaces those that are there, and turns nothing on");
    g_CanWrite = false;
    Check(!Modules_SetOn(other, true, Make("three")) && !Modules_IsOn(other), "it says if that failed");
    Check(Restart("four") == 0 && Read(game_name) == "three", "an old one stays if it can't be replaced");

    const bool had_none = !Modules_HasGameSpeed();
    const std::string plugins = "sdmc:/kaihen/plugins/", name = "nx2-imgui-game-speed", file = plugins + name + ".nso", moved = plugins + name + "/" + name + ".nso";
    mkdir("sdmc:/kaihen", 0700);
    mkdir(plugins.c_str(), 0700);
    mkdir((plugins + name).c_str(), 0700);
    Check(had_none && Restart("four") == 0 && !Modules_HasGameSpeed(), "the plugin's old version isn't there, also if its empty folder is");
    fclose(fopen(file.c_str(), "wb"));
    Check(Restart("four") == 0 && Modules_HasGameSpeed(), "it's found where people put it");
    rename(file.c_str(), moved.c_str());
    Check(Restart("four") == 0 && Modules_HasGameSpeed(), "and where kaihen moves it");
    remove(moved.c_str());
    Check(Modules_HasGameSpeed() && Restart("four") == 0 && !Modules_HasGameSpeed(), "if it's deleted, it's only gone after a restart");
    return CheckResult();
}
