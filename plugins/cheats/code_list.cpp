#include "code_list.h"
#include "cheat_link.h"
#include "nx2-imgui/overlay.h"
#include <algorithm>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string_view>
#include <sys/stat.h>

#define SAVE_FOLDER "sdmc:/config/nx2-imgui-cheats"

static CodeList         g_List;
static CheatCodes       g_Codes; // what the helper runs, or will run
static bool             g_NeedsSend, g_HasReadSaved;
static std::vector<u32> g_SavedIds;

static std::string GetPath(u64 program_id, std::vector<u8> build_id)
{
    // files only have the start of it in their name
    build_id.resize(8);
    char path[80];
    int length = snprintf(path, sizeof(path), "/kaihen/contents/%016lx/cheats/", (unsigned long)(program_id & ~0xFFFul));
    for (const u8 value : build_id)
        length += snprintf(path + length, sizeof(path) - length, "%02X", value);
    return std::string(path) + ".txt";
}

bool CodeList_Connect(Game& game, u64 link, u64 program_id)
{
    g_List = {};
    g_SavedIds.clear();
    g_NeedsSend = g_HasReadSaved = false;
    if (!game.Read(link + offsetof(CheatLink, Codes), &g_Codes, sizeof(g_Codes)))
        return false;
    const std::vector<GameModule> modules = game.FindModules();
    // the first one is the game's loader
    const std::vector<u8> id = modules.size() > 1 ? game.ReadBuildId(modules[1]) : std::vector<u8>();
    if (id.empty())
    {
        Overlay_Log("can't find the build id of the game, so there are no cheat codes for it");
        return true;
    }
    g_Codes.MainAddress = modules[1].Start;
    g_List.Path = GetPath(program_id, id);
    return true;
}

void CodeList_Update(Game& game, u64 link)
{
    if (!g_NeedsSend)
        return;
    const u64 address = link + offsetof(CheatLink, Codes);
    // odd while the rest changes
    g_Codes.Sequence |= 1;
    const size_t size = offsetof(CheatCodes, Words) + g_Codes.WordCount * sizeof(u32);
    if (!game.Write(address, &g_Codes.Sequence, sizeof(g_Codes.Sequence)) || !game.Write(address, &g_Codes, size))
        return;
    g_Codes.Sequence++;
    g_NeedsSend = !game.Write(address, &g_Codes.Sequence, sizeof(g_Codes.Sequence));
}

// nothing if there is no file
static bool ReadFile(const std::string& path, std::string* out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (f == nullptr)
        return errno == ENOENT;
    char part[0x1000];
    while (const size_t size = fread(part, 1, sizeof(part), f))
        out->append(part, size);
    const bool ok = ferror(f) == 0;
    fclose(f);
    return ok;
}

// fnv-1a. it's saved too, so it has to stay the same in all versions
static u32 GetId(const CodeCheat& cheat)
{
    const std::string_view words((const char*)cheat.Words.data(), cheat.Words.size() * sizeof(u32));
    u32 id = 0x811C9DC5;
    for (const std::string_view part : { std::string_view(cheat.Name), words })
        for (const char value : part)
            id = (id ^ (u8)value) * 0x01000193;
    return id;
}

static std::vector<u32> GetRunning()
{
    std::vector<u32> ids;
    for (u32 i = 0; i < g_Codes.WordCount; i += 2 + g_Codes.Words[i + 1])
        ids.push_back(g_Codes.Words[i]);
    return ids;
}

// those that are on. false if they don't fit
static bool PackCodes()
{
    const auto& cheats = g_List.Cheats;
    const bool are_any_on = std::any_of(cheats.begin(), cheats.end(), [](const ListedCheat& cheat) { return cheat.IsOn; });
    std::vector<u32> words;
    for (const ListedCheat& cheat : cheats)
    {
        if (!cheat.IsOn && !(are_any_on && cheat.IsMaster && cheat.IsValid))
            continue;
        words.insert(words.end(), { cheat.Id, (u32)cheat.Words.size() });
        words.insert(words.end(), cheat.Words.begin(), cheat.Words.end());
    }
    if (words.size() > CheatWordCount)
        return false;
    // odd if the plugin was stopped before the helper got them
    if ((g_Codes.Sequence & 1) == 0 && std::equal(words.begin(), words.end(), g_Codes.Words, g_Codes.Words + g_Codes.WordCount))
        return true;
    std::copy(words.begin(), words.end(), g_Codes.Words);
    g_Codes.WordCount = words.size();
    g_NeedsSend = true;
    return true;
}

// next to the settings of other plugins, with the build id as its name
static std::string GetSavePath() { return SAVE_FOLDER + g_List.Path.substr(g_List.Path.rfind('/')); }

static void ReadSaved()
{
    const std::string path = GetSavePath();
    std::string text;
    // the second one is still there if saving was cut off
    if (!ReadFile(path, &text) || (text.empty() && !ReadFile(path + ".tmp", &text)))
        Overlay_Log("can't read %s", path.c_str());
    const char* start = text.c_str();
    char* end;
    for (u32 id; id = strtoul(start, &end, 16), end != start; start = end)
        g_SavedIds.push_back(id);
}

static void FindSaved()
{
    std::vector<u32> missing = g_SavedIds, on, saved;
    g_List.Saved.clear();
    for (size_t i = 0; i < g_List.Cheats.size(); i++)
    {
        const ListedCheat& cheat = g_List.Cheats[i];
        if (cheat.IsOn)
            on.push_back(cheat.Id);
        const auto found = std::find(missing.begin(), missing.end(), cheat.Id);
        if (found == missing.end() || cheat.IsMaster || !cheat.IsValid)
            continue;
        missing.erase(found);
        saved.push_back(cheat.Id);
        g_List.Saved.push_back(i);
    }
    // of two that are the same, the other one can be on
    std::sort(on.begin(), on.end());
    std::sort(saved.begin(), saved.end());
    g_List.IsSaved = on == saved;
}

void CodeList_Read()
{
    if (g_List.Path.empty())
        return;
    std::string text;
    const bool ok = Overlay_OpenSdCard() && ReadFile("sdmc:" + g_List.Path, &text);
    if (!ok && !g_List.HasError)
        Overlay_Log("can't read %s", g_List.Path.c_str());
    g_List.HasError = !ok;
    if (!ok)
        return;
    g_List.HasFile = !text.empty();
    g_List.Cheats.clear();
    // the plugin may have been restarted. one that was changed in the file is off
    std::vector<u32> running = GetRunning();
    for (CodeCheat& cheat : CodeFile_Parse(text))
    {
        const u32 id = GetId(cheat);
        const auto found = std::find(running.begin(), running.end(), id);
        const bool is_on = !cheat.IsMaster && found != running.end();
        // some files have the same one twice, then the other one isn't on too
        if (found != running.end())
            running.erase(found);
        g_List.Cheats.push_back({ std::move(cheat), id, is_on });
    }
    PackCodes();
    if (!g_HasReadSaved)
        ReadSaved();
    g_HasReadSaved = true;
    FindSaved();
}

const CodeList& CodeList_Get() { return g_List; }

bool CodeList_SetOn(size_t index, bool is_on)
{
    ListedCheat& cheat = g_List.Cheats[index];
    cheat.IsOn = is_on;
    const bool ok = PackCodes();
    cheat.IsOn = is_on && ok;
    FindSaved();
    return ok;
}

bool CodeList_Save()
{
    std::vector<u32> ids;
    std::string text;
    for (const ListedCheat& cheat : g_List.Cheats)
    {
        if (!cheat.IsOn)
            continue;
        char line[16];
        snprintf(line, sizeof(line), "%08X\n", cheat.Id);
        text += line;
        ids.push_back(cheat.Id);
    }
    // if this fails, opening the file does too
    mkdir("sdmc:/config", 0777);
    mkdir(SAVE_FOLDER, 0777);
    const std::string path = GetSavePath();
    if (!Overlay_ReplaceFile(path.c_str(), (path + ".tmp").c_str(), text.data(), text.size()))
        return false;
    g_SavedIds = ids;
    FindSaved();
    return true;
}

bool CodeList_Load()
{
    const std::vector<ListedCheat> before = g_List.Cheats;
    for (ListedCheat& cheat : g_List.Cheats)
        cheat.IsOn = false;
    for (const size_t i : g_List.Saved)
        g_List.Cheats[i].IsOn = true;
    const bool ok = PackCodes();
    if (!ok)
        g_List.Cheats = before;
    FindSaved();
    return ok;
}
