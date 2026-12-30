#include "modules.h"
#include "directory.h"
#include "game_modules.h"
#include <unistd.h>

#define FOLDER "/config/nx2-imgui-game-speed/games"
#define GAMES  "sdmc:" FOLDER "/plugins/"
#define NAME   "/game-speed.nso"

static bool   g_IsAdded;
static Result g_Error;

static std::string GetPath(u64 program_id)
{
    char name[17];
    snprintf(name, sizeof(name), "%016lx", (unsigned long)(program_id & ~0xFFFul));
    return std::string(GAMES) + name + NAME;
}

// after an update of the plugin
static void UpdateFiles(const ModuleFile& file)
{
    std::vector<std::string> paths;
    const int error = Overlay_OpenSdCard() ? ListDirectory(GAMES, [&](const dirent& entry) { paths.push_back(std::string(GAMES) + entry.d_name + NAME); }) : EIO;
    if (error != 0 && error != ENOENT)
        Overlay_Log("can't list " GAMES ": errno %d", error);
    for (const std::string& path : paths)
        if (access(path.c_str(), F_OK) == 0)
            GameModules_Write(path, file.Data, file.Size); // logs if it fails. the old one asks for a restart of the game
}

void Modules_Start(const ModuleFile& file)
{
    if (g_IsAdded || g_Error == HenResult_UnknownCommand)
        return;
    static Service hen; // kaihen adds them for as long as this is open
    g_Error = GameModules_Add(&hen, FOLDER);
    g_IsAdded = R_SUCCEEDED(g_Error);
    if (g_IsAdded)
        UpdateFiles(file);
}

Result Modules_GetError() { return g_Error; }

bool Modules_IsOn(u64 program_id) { return Overlay_OpenSdCard() && access(GetPath(program_id).c_str(), F_OK) == 0; }

bool Modules_SetOn(u64 program_id, bool is_on, const ModuleFile& file)
{
    const std::string path = GetPath(program_id);
    if (is_on)
        return GameModules_Write(path, file.Data, file.Size);
    if (!Overlay_OpenSdCard())
        return false;
    Result commit = 0;
    if ((remove(path.c_str()) != 0 && errno != ENOENT) || R_FAILED(commit = fsdevCommitDevice("sdmc")))
    {
        Overlay_Log("can't remove %s: 0x%x", path.c_str(), R_FAILED(commit) ? commit : fsdevGetLastResult());
        return false;
    }
    return true;
}
