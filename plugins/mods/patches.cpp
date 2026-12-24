#include "patches.h"
#include "nx2-imgui/game.h"
#include "nx2-imgui/overlay.h"
#include <algorithm>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static constexpr u64    HeaderSize = 0x100; // offsets in a patch count it, but it isn't in memory
static constexpr size_t MaxIdSize = 32;
static constexpr u64    MinGameCode = 0x100000; // what is smaller is from the system or a plugin

struct Module
{
    u64             Start, End; // of the code
    std::vector<u8> Id;         // without zeros at the end. empty if it wasn't found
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

static void Trim(std::vector<u8>* id)
{
    while (!id->empty() && id->back() == 0)
        id->pop_back();
}

// the linker leaves a note with it, usually near the end
static std::vector<u8> FindId(Game& game, const MemoryInfo& region)
{
    struct Note
    {
        u32  NameSize, Size, Type;
        char Name[4];
        u8   Id[MaxIdSize];
    };
    static constexpr u64 part_size = 0x10000;
    std::vector<u8> part(part_size + sizeof(Note));
    for (u64 end = region.size; end != 0;)
    {
        const u64 start = end > part_size ? end - part_size : 0, size = std::min(region.size - start, (u64)part.size());
        if (!game.Read(region.addr + start, part.data(), size))
            return {};
        for (u64 i = 0; i + offsetof(Note, Id) < size; i += 4)
        {
            Note note = {};
            memcpy(&note, &part[i], std::min(size - i, (u64)sizeof(note)));
            if (note.NameSize != 4 || note.Type != 3 || memcmp(note.Name, "GNU", 4) != 0 || note.Size == 0 || note.Size > MaxIdSize)
                continue;
            std::vector<u8> id(note.Id, note.Id + note.Size);
            Trim(&id);
            return id;
        }
        end = start;
    }
    return {};
}

static std::vector<Module> FindModules(Game& game)
{
    std::vector<Module> modules;
    game.Walk([&](const MemoryInfo& region)
    {
        if (region.type != MemType_CodeStatic)
            return true;
        if ((region.perm & Perm_X) != 0)
            modules.push_back({ region.addr, region.addr + region.size, {} });
        else if (region.perm == Perm_R && !modules.empty() && modules.back().Id.empty())
            modules.back().Id = FindId(game, region);
        return true;
    });
    return modules;
}

static std::vector<u8> GetId(const std::string& path)
{
    std::vector<u8> id;
    unsigned value;
    for (const char* text = path.c_str() + path.rfind('/') + 1; sscanf(text, "%2x", &value) == 1 && text[0] != '.'; text += 2)
        id.push_back(value);
    Trim(&id);
    return id;
}

static u64 ReadNumber(FILE* f, int bytes)
{
    u64 value = 0;
    for (int i = 0; i < bytes; i++)
        value = value << 8 | (u8)fgetc(f);
    return value;
}

// each change in it differs from the game's own code, so one that is there is enough. another mod can have others
static void Compare(Game& game, const Module& module, PatchFile* file)
{
    FILE* f = fopen(file->Path.c_str(), "rb");
    if (f == nullptr)
        return;
    char magic[5] = {};
    const bool is_ips32 = fread(magic, 1, sizeof(magic), f) == sizeof(magic) && memcmp(magic, "IPS32", sizeof(magic)) == 0;
    while (true)
    {
        const u64 offset = ReadNumber(f, is_ips32 ? 4 : 3);
        if (feof(f) || ferror(f) || offset == (is_ips32 ? 0x45454F46 : 0x454F46)) // EEOF and EOF
            break;
        const u64 size = ReadNumber(f, 2), count = size != 0 ? size : ReadNumber(f, 2);
        std::vector<u8> wanted(count), found(count);
        if (size != 0)
            wanted.resize(fread(wanted.data(), 1, count, f));
        else
            std::fill(wanted.begin(), wanted.end(), fgetc(f));
        const u64 address = module.Start + offset - HeaderSize;
        if (feof(f) || ferror(f))
            break;
        // the game changes its data itself
        if (count == 0 || offset < HeaderSize || address + count > module.End)
            continue;
        file->Changes.push_back({ address, address + count });
        if (file->Use == PatchUse_Used)
            continue;
        if (!game.Read(address, found.data(), count))
            break;
        file->Use = wanted == found ? PatchUse_Used : PatchUse_NotUsed;
    }
    fclose(f);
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
    const std::vector<Module> modules = FindModules(game);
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
                Compare(game, module, &files.back());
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
    game.Close();
    game.Disconnect();
    return uses;
}
