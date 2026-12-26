#include "patches.h"
#include "nx2-imgui/game.h"
#include "nx2-imgui/overlay.h"
#include <algorithm>
#include <stdio.h>
#include <string.h>

static constexpr u64    HeaderSize = 0x100; // offsets in a patch count it, but it isn't in memory
static constexpr u64    MinGameCode = 0x100000; // what is smaller is from the system or a plugin

struct Module
{
    u64             Start, End; // of the code
    std::vector<u8> Id;
};

struct Range
{
    u64 Start, End;
};

// an .ips file for a module
struct PatchFile
{
    size_t             Mod;
    std::string        Path;
    PatchUse           Use;
    std::vector<Range> Changes; // of the code
};

static std::vector<u8> GetId(const std::string& path)
{
    std::vector<u8> id;
    unsigned value;
    for (const char* text = path.c_str() + path.rfind('/') + 1; sscanf(text, "%2x", &value) == 1 && text[0] != '.'; text += 2)
        id.push_back(value);
    while (!id.empty() && id.back() == 0)
        id.pop_back();
    return id;
}

static bool ReadFile(const std::string& path, std::string* out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (f == nullptr)
        return false;
    char part[0x1000];
    while (const size_t size = fread(part, 1, sizeof(part), f))
        out->append(part, size);
    const bool ok = ferror(f) == 0;
    fclose(f);
    return ok;
}

// each change in it differs from the game's own code, so one that is there is enough. another mod can have others
static void Compare(Game& game, u64 pid, const Module& module, PatchFile* file)
{
    // all of it first, so that the game isn't open for long
    std::string data;
    if (!ReadFile(file->Path, &data) || R_FAILED(game.Open(pid)))
        return;
    const bool is_ips32 = data.starts_with("IPS32");
    size_t at = 5;
    const auto read_number = [&](int bytes)
    {
        u64 value = 0;
        for (int i = 0; i < bytes; i++, at++)
            value = value << 8 | (at < data.size() ? (u8)data[at] : 0);
        return value;
    };
    std::vector<char> found;
    while (true)
    {
        const u64 offset = read_number(is_ips32 ? 4 : 3);
        if (at > data.size() || offset == (is_ips32 ? 0x45454F46 : 0x454F46)) // EEOF and EOF
            break;
        // without a size it's the same byte many times
        const u64 size = read_number(2), count = size != 0 ? size : read_number(2);
        const char* const wanted = data.data() + at;
        at += size != 0 ? size : 1;
        if (at > data.size())
            break;
        const u64 address = module.Start + offset - HeaderSize;
        // the game changes its data itself
        if (count == 0 || offset < HeaderSize || address + count > module.End)
            continue;
        file->Changes.push_back({ address, address + count });
        if (file->Use == PatchUse_Used)
            continue;
        found.resize(count);
        if (!game.Read(address, found.data(), count))
            break;
        const bool is_same = size != 0 ? memcmp(found.data(), wanted, count) == 0 :
            std::all_of(found.begin(), found.end(), [&](char value) { return value == *wanted; });
        file->Use = is_same ? PatchUse_Used : PatchUse_NotUsed;
    }
    game.Close();
}

// kaihen uses both if two mods change the same code, and then only the last one is there
static bool IsReplaced(const PatchFile& file, const std::vector<PatchFile>& files)
{
    return std::all_of(file.Changes.begin(), file.Changes.end(), [&](const Range& change)
    {
        return std::any_of(files.begin(), files.end(), [&](const PatchFile& other)
        {
            return other.Mod != file.Mod && other.Use == PatchUse_Used &&
                std::any_of(other.Changes.begin(), other.Changes.end(), [&](const Range& by) { return by.Start < change.End && change.Start < by.End; });
        });
    });
}

static std::string GetText(const std::vector<u8>& id)
{
    std::string text;
    char part[3];
    for (const u8 value : id)
    {
        snprintf(part, sizeof(part), "%02x", value);
        text += part;
    }
    return text.empty() ? "unknown" : text;
}

std::vector<PatchUse> Patches_Check(u64 pid, const std::vector<std::vector<std::string>>& mods)
{
    std::vector<PatchUse> uses;
    for (const std::vector<std::string>& paths : mods)
        uses.push_back(paths.empty() ? PatchUse_None : PatchUse_Unknown);
    Game game;
    if (const Result rc = game.Open(pid); R_FAILED(rc))
    {
        Overlay_Log("can't look for patches in the game: 0x%x", rc);
        return uses;
    }
    std::vector<Module> modules;
    for (const GameModule& module : game.FindModules())
        modules.push_back({ module.Start, module.CodeEnd, game.ReadBuildId(module) });
    game.Close();
    Overlay_Log("looked for patches in the game, it has %zu parts with code", modules.size());
    bool has_large = false, knows_all = true; // the homebrew menu only has a small part
    for (const Module& module : modules)
    {
        const bool is_large = module.End - module.Start >= MinGameCode;
        has_large |= is_large;
        knows_all &= !is_large || !module.Id.empty();
        if (is_large)
            Overlay_Log("the game has code with the build id %s", GetText(module.Id).c_str());
    }
    std::vector<PatchFile> files;
    for (size_t i = 0; i < mods.size(); i++)
    {
        bool has_match = false;
        for (const std::string& path : mods[i])
            for (const Module& module : modules)
            {
                if (module.Id.empty() || module.Id != GetId(path))
                    continue;
                has_match = true;
                files.push_back({ i, path, PatchUse_Unknown, {} });
                Compare(game, pid, module, &files.back());
            }
        if (!has_match && has_large && knows_all && !mods[i].empty())
        {
            uses[i] = PatchUse_OtherVersion;
            Overlay_Log("%s is for another version of the game", mods[i][0].c_str());
        }
    }
    for (const PatchFile& file : files)
    {
        const PatchUse use = file.Use == PatchUse_NotUsed && IsReplaced(file, files) ? PatchUse_Replaced : file.Use;
        uses[file.Mod] = std::max(uses[file.Mod], use); // what is wrong with one of them counts
        const char* text = use == PatchUse_Used ? "used" : use == PatchUse_Replaced ? "replaced by the patch of another mod" :
            use == PatchUse_NotUsed ? "not used" : "can't tell if it's used";
        Overlay_Log("%s: %s", file.Path.c_str(), text);
    }
    if (game.Connected)
        game.Disconnect();
    return uses;
}
