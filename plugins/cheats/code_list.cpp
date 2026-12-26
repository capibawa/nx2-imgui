#include "code_list.h"
#include "cheat_link.h"
#include "nx2-imgui/overlay.h"
#include <algorithm>
#include <errno.h>
#include <functional>
#include <stddef.h>
#include <stdio.h>
#include <string_view>

static CodeList   g_List;
static CheatCodes g_Codes; // what the helper runs, or will run
static bool       g_NeedsSend;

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
    g_NeedsSend = false;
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

static u32 GetId(const CodeCheat& cheat)
{
    const std::string_view words((const char*)cheat.Words.data(), cheat.Words.size() * sizeof(u32));
    return std::hash<std::string>()(cheat.Name + std::string(words));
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
}

const CodeList& CodeList_Get() { return g_List; }

bool CodeList_SetOn(size_t index, bool is_on)
{
    ListedCheat& cheat = g_List.Cheats[index];
    cheat.IsOn = is_on;
    if (PackCodes())
        return true;
    cheat.IsOn = false;
    return false;
}
