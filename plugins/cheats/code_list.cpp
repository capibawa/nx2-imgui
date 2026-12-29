#include "code_list.h"
#include "cheat_link.h"
#include "nx2-imgui/overlay.h"
#include <algorithm>
#include <charconv>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <string_view>
#include <sys/stat.h>

#define SAVE_FOLDER "/config/nx2-imgui-cheats"

static CodeList         g_List;
static CheatCodes       g_Codes; // what the helper runs, or will run
static bool             g_NeedsSend;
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

enum ReadResult
{
    ReadResult_Ok,
    ReadResult_Missing,
    ReadResult_Failed,
};

static ReadResult ReadFile(const std::string& path, std::string* out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (f == nullptr)
        return errno == ENOENT ? ReadResult_Missing : ReadResult_Failed;
    char part[0x1000];
    while (const size_t size = fread(part, 1, sizeof(part), f))
        out->append(part, size);
    const bool ok = ferror(f) == 0;
    fclose(f);
    return ok ? ReadResult_Ok : ReadResult_Failed;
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

// each line has the 8 digits of an id. returns the first one that hasn't, or 0
static int ParseSaved(std::string_view text, std::vector<u32>* out)
{
    for (int number = 1; !text.empty(); number++)
    {
        const size_t length = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, length);
        text.remove_prefix(std::min(length + 1, text.size()));
        // somebody may have changed it on a pc
        if (line.ends_with('\r'))
            line.remove_suffix(1);
        if (line.empty())
            continue;
        u32 id = 0;
        const char* end = line.data() + line.size();
        if (line.size() != 8 || std::from_chars(line.data(), end, id, 16).ptr != end)
            return number;
        out->push_back(id);
    }
    return 0;
}

static void ReadSaved()
{
    g_SavedIds.clear();
    g_List.SavedPath = GetSavePath();
    std::string text;
    ReadResult result = ReadFile("sdmc:" + g_List.SavedPath, &text);
    if (result == ReadResult_Missing)
    {
        // this one is still there if saving was cut off
        g_List.SavedPath += ".tmp";
        result = ReadFile("sdmc:" + g_List.SavedPath, &text);
    }
    if (result != ReadResult_Ok)
    {
        g_List.SavedState = result == ReadResult_Missing ? SaveState_Missing : SaveState_ReadError;
        if (result == ReadResult_Failed)
            Overlay_Log("can't read %s", g_List.SavedPath.c_str());
        return;
    }
    std::vector<u32> ids;
    g_List.InvalidLine = ParseSaved(text, &ids);
    g_List.SavedState = g_List.InvalidLine == 0 ? SaveState_Loaded : SaveState_Invalid;
    if (g_List.InvalidLine == 0)
        g_SavedIds = std::move(ids);
    else
        Overlay_Log("line %d of %s isn't the id of a cheat", g_List.InvalidLine, g_List.SavedPath.c_str());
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
    const bool ok = Overlay_OpenSdCard() && ReadFile("sdmc:" + g_List.Path, &text) != ReadResult_Failed;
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
    if (g_List.SavedState == SaveState_Unread)
        ReadSaved();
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
    if (!g_List.CanUseSaved())
        return false;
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
    mkdir("sdmc:" SAVE_FOLDER, 0777);
    const std::string path = "sdmc:" + GetSavePath();
    if (!Overlay_ReplaceFile(path.c_str(), (path + ".tmp").c_str(), text.data(), text.size()))
        return false;
    g_SavedIds = ids;
    g_List.SavedState = SaveState_Loaded;
    FindSaved();
    return true;
}

bool CodeList_Load()
{
    if (!g_List.CanUseSaved())
        return false;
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

void CodeList_RetrySaved()
{
    ReadSaved();
    FindSaved();
}
