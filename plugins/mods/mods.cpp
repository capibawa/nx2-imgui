#include "mods.h"
#include "nx2-imgui/overlay.h"
#include <algorithm>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <utility>

#define KAIHEN "sdmc:/kaihen"
#define CONTENTS KAIHEN "/contents"

static constexpr char ByHandName[] = "Other files", SetEnding[] = ".set", PatchesPrefix[] = "nx2-imgui ";

static std::string GetIdText(u64 id)
{
    char text[17];
    snprintf(text, sizeof(text), "%016lx", (unsigned long)id);
    return text;
}

static std::string GetGameFolder(u64 id) { return CONTENTS "/" + GetIdText(id); }
static std::string GetModFolder(u64 id, const std::string& name) { return GetGameFolder(id) + "/mods/" + name; }

// kaihen only takes those that are named like this: a part of a build id
static bool IsPatch(const std::string& path)
{
    const std::string name = path.substr(path.rfind('/') + 1);
    const size_t digits = strspn(name.c_str(), "0123456789abcdefABCDEF");
    return digits >= 2 && digits <= 64 && digits % 2 == 0 && (name.substr(digits) == ".ips" || name.substr(digits) == ".ips32");
}

static bool IsExefsPatch(const std::string& path) { return path.starts_with("exefs/") && path.rfind('/') == strlen("exefs") && IsPatch(path); }

bool IsSameName(const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) == 0; }
bool ComesBefore(const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; }
bool HasName(const std::vector<std::string>& names, const std::string& name)
{
    return std::any_of(names.begin(), names.end(), [&](const std::string& other) { return IsSameName(other, name); });
}

std::string Shorten(const std::string& text, size_t max_length)
{
    if (text.size() <= max_length)
        return text;
    while ((text[max_length] & 0xC0) == 0x80) // not in the middle of a character
        max_length--;
    return text.substr(0, max_length) + "...";
}

// what kaimods put there. each line has a path, a tab and more. in a journal, a letter and a tab come first
static bool ReadKaiMods(u64 id, PathHashes* out)
{
    const std::string folder = "sdmc:/kaihen/mods/.state/" + GetIdText(id), prefix = "kaihen/contents/" + GetIdText(id) + "/";
    std::vector<Entry> entries;
    if (!ReadFolder(folder, &entries))
        return false;
    for (const Entry& entry : entries)
    {
        const std::string& name = entry.Name;
        // on, putting back a save, waiting to be deleted, and cut off while turning it on
        if (IsIgnored(name) || (!name.ends_with(".on") && !name.ends_with(".undo") && !name.ends_with(".gone") && !name.ends_with(".journal")))
            continue;
        const auto use = [&](char* line)
        {
            if (line[1] == '\t')
                line += 2;
            line[strcspn(line, "\t")] = 0;
            if (strncasecmp(line, prefix.c_str(), prefix.size()) == 0)
                out->push_back(HashPath(line + prefix.size()));
        };
        if (!ReadLines(folder + "/" + name, use))
            return false;
    }
    Sort(out);
    return true;
}

// the makefile gives it this build id
static bool IsCheatHelper(const std::string& path, bool* ok)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (f == nullptr)
        return *ok = false;
    char header[0x50];
    const bool is_helper = fread(header, 1, sizeof(header), f) == sizeof(header) && memcmp(header, "NSO0", 4) == 0 && memcmp(header + 0x40, "nx2-imgui-cheats", 16) == 0;
    fclose(f);
    return is_helper;
}

// moved.txt gets longer with each change. a line is the path of a file, or - and its hash once it left again
static bool ReadPlaced(const std::string& path, PathHashes* out)
{
    PathHashes left;
    const auto take_away = [&]
    {
        Sort(out);
        Sort(&left);
        *out = GetWithout(*out, left);
        left.clear();
    };
    const bool ok = ReadLines(path, [&](char* line)
    {
        // it was cut off, and WriteList ended it. no file moved because of it
        if (line[strlen(line) - 1] == '\t')
            return;
        if (line[0] == '-')
            return left.push_back(strtoul(line + 1, nullptr, 16));
        // it's back
        if (!left.empty())
            take_away();
        out->push_back(HashPath(line));
    }, true);
    take_away();
    return ok;
}

static std::string GetPatchPrefix(u64 id) { return PatchesPrefix + GetIdText(id) + " "; }

// each folder with patches gets one of its own there, kaihen doesn't look any deeper, or at longer paths
static std::string GetPatchTarget(u64 id, const std::string& mod, const std::string& path)
{
    const size_t end = path.rfind('/');
    std::string folder = path.substr(0, end);
    if (const size_t slash = folder.find('/'); slash != std::string::npos)
        folder.replace(slash, 1, "; ");
    const char* kind = path.starts_with("nro_patches/") ? "nro_patches" : "exefs_patches";
    const std::string root = KAIHEN "/" + std::string(kind) + "/" + GetPatchPrefix(id), file = path.substr(end);
    std::string name = mod + "; " + folder;
    if (const size_t max_length = strlen("sdmc:") + 256 - root.size() - file.size(); name.size() > max_length)
    {
        char hash[24];
        snprintf(hash, sizeof(hash), " %016lx", (unsigned long)HashPath(name.c_str()));
        name = Shorten(name, max_length - strlen("...") - strlen(hash)) + hash;
    }
    return root + name + file;
}

static bool ReadPatches(u64 id, Mod* mod)
{
    mod->Patches.clear();
    const std::string base = GetModFolder(id, mod->Name) + "/";
    bool ok = true;
    const std::function<bool(const std::string&, bool)> read = [&](const std::string& folder, bool has_sets)
    {
        std::vector<Entry> entries;
        if (!ReadFolder(base + folder, &entries))
            return false;
        for (const Entry& entry : entries)
        {
            const std::string path = folder + "/" + entry.Name;
            if (entry.IsFolder && has_sets && !read(path, false))
                return false;
            if (entry.IsFolder || !IsPatch(path))
                continue;
            Patch patch = { .Path = path, .Target = GetPatchTarget(id, mod->Name, path), .Size = entry.Size };
            u64 size = 0;
            const EntryType type = GetType(patch.Target, &size);
            ok &= type != Entry_Unreadable;
            patch.IsThere = type != Entry_None;
            patch.IsSame = type == Entry_File && size == entry.Size && HasSameContent(base + path, patch.Target);
            mod->Patches.push_back(std::move(patch));
        }
        return true;
    };
    return read("exefs", false) && read("exefs_patches", true) && read("nro_patches", true) && ok;
}

struct PatchFolder
{
    u64         Id;
    std::string Path;
};

// the ones we made
static bool ReadPatchFolders(std::vector<PatchFolder>* out)
{
    for (const char* root : { KAIHEN "/exefs_patches", KAIHEN "/nro_patches" })
    {
        std::vector<Entry> entries;
        if (!ReadFolder(root, &entries))
            return false;
        for (const Entry& entry : entries)
        {
            if (!entry.IsFolder || !entry.Name.starts_with(PatchesPrefix))
                continue;
            const u64 id = strtoul(entry.Name.c_str() + strlen(PatchesPrefix), nullptr, 16);
            if (entry.Name.starts_with(GetPatchPrefix(id)))
                out->push_back({ id, std::string(root) + "/" + entry.Name });
        }
    }
    return true;
}

static bool ReadPlacedPatches(u64 id, std::vector<std::string>* out)
{
    std::vector<PatchFolder> folders;
    if (!ReadPatchFolders(&folders))
        return false;
    for (const PatchFolder& folder : folders)
    {
        std::vector<Entry> entries;
        if (folder.Id == id && !ReadFolder(folder.Path, &entries))
            return false;
        for (const Entry& entry : entries)
            if (!entry.IsFolder && !IsIgnored(entry.Name))
                out->push_back(folder.Path + "/" + entry.Name);
    }
    return true;
}

PathHashes Mod::GetPatchHashes() const
{
    PathHashes hashes;
    for (const Patch& patch : Patches)
        hashes.push_back(HashPath(patch.Path.c_str()));
    Sort(&hashes);
    return hashes;
}

bool Mod::IsInPlace() const
{
    return !Placed.empty() || std::any_of(Patches.begin(), Patches.end(), [](const Patch& patch) { return patch.IsThere; });
}

static bool ReadOwn(u64 id, Mod* mod)
{
    mod->Own.clear();
    mod->Size = 0;
    const bool ok = WalkFiles(GetModFolder(id, mod->Name), [&](const std::string& path, u64 size)
    {
        if (IsExefsPatch(path))
            return;
        mod->Own.push_back(HashPath(path.c_str()));
        mod->Size += size;
    });
    Sort(&mod->Own);
    if (!ok || !ReadPatches(id, mod))
        return false;
    for (const Patch& patch : mod->Patches)
        mod->Size += patch.Size;
    return true;
}

static bool ReadMod(u64 id, const std::string& name, Mod* mod)
{
    const std::string folder = GetModFolder(id, name);
    *mod = { .Name = name };
    const EntryType flag = GetType(folder + "/on.flag"), list = GetType(folder + "/moved.txt");
    if (flag == Entry_Unreadable || list == Entry_Unreadable || !ReadOwn(id, mod) || (list != Entry_None && !ReadPlaced(folder + "/moved.txt", &mod->Placed)))
        return false;
    mod->IsWanted = flag != Entry_None;
    mod->Files = Join(mod->Own, mod->Placed);
    mod->FileCount = Join(mod->Files, mod->GetPatchHashes()).size();
    return true;
}

static bool ReadModNames(u64 id, std::vector<std::string>* out)
{
    std::vector<Entry> entries;
    out->clear();
    if (!ReadFolder(GetGameFolder(id) + "/mods", &entries))
        return false;
    for (const Entry& entry : entries)
        if (entry.IsFolder && entry.Name[0] != '.' && !IsSameName(entry.Name, "__MACOSX"))
            out->push_back(entry.Name);
    std::sort(out->begin(), out->end(), ComesBefore);
    return true;
}

static bool ReadSets(u64 id, std::vector<ModSet>* out)
{
    const std::string folder = GetGameFolder(id) + "/mods/";
    std::vector<Entry> entries;
    if (!ReadFolder(folder, &entries))
        return false;
    for (const Entry& entry : entries)
    {
        if (entry.IsFolder || entry.Name[0] == '.' || !entry.Name.ends_with(SetEnding))
            continue;
        ModSet set = { entry.Name.substr(0, entry.Name.size() - strlen(SetEnding)), {} };
        if (!ReadLines(folder + entry.Name, &set.Mods))
            return false;
        out->push_back(std::move(set));
    }
    std::sort(out->begin(), out->end(), [](const ModSet& a, const ModSet& b) { return ComesBefore(a.Name, b.Name); });
    return true;
}

static std::string GetFreeName(const GameMods& game)
{
    std::string name = ByHandName;
    const auto is_used = [&](const Mod& mod) { return IsSameName(mod.Name, name); };
    for (int i = 2; std::any_of(game.Mods.begin(), game.Mods.end(), is_used); i++)
        name = std::string(ByHandName) + " " + std::to_string(i);
    return name;
}

bool Mods_Read(u64 id, GameMods* out)
{
    *out = { .Id = id };
    const std::string folder = GetGameFolder(id);
    std::vector<std::string> names;
    if (!Overlay_OpenSdCard() || !ReadModNames(id, &names) || !ReadKaiMods(id, &out->KaiMods) || !ReadSets(id, &out->Sets) ||
        !ReadLines(folder + "/mods/order.txt", &out->Order) || !ReadLines(folder + "/mods/all-off.txt", &out->AllOff))
        return false;
    PathHashes known = out->KaiMods;
    for (const std::string& name : names)
    {
        Mod mod;
        if (!ReadMod(id, name, &mod))
            return false;
        known = Join(known, mod.Placed);
        out->Mods.push_back(std::move(mod));
    }
    if (!ReadPlacedPatches(id, &out->Strays))
        return false;
    for (const Mod& mod : out->Mods)
        for (const Patch& patch : mod.Patches)
            std::erase_if(out->Strays, [&](const std::string& path) { return IsSameName(path, patch.Target); });

    Mod by_hand = { .IsWanted = true, .IsByHand = true };
    bool can_read = true; // or the helper would be moved like any other file
    const bool ok = WalkFiles(folder, [&](const std::string& path, u64 size)
    {
        const u64 hash = HashPath(path.c_str());
        // the old version of a file doesn't count
        for (Mod& mod : out->Mods)
            if (Contains(mod.Placed, hash) && !Contains(mod.Own, hash) && !(IsExefsPatch(path) && Contains(mod.GetPatchHashes(), hash)))
                mod.Size += size;
        if (Contains(known, hash))
            return;
        const bool is_helper = strncasecmp(path.c_str(), "exefs/subsdk", 12) == 0 && IsCheatHelper(folder + "/" + path, &can_read);
        if (!can_read)
            LogFailure("read", path);
        (is_helper ? out->Cheats : by_hand.Placed).push_back(hash);
        by_hand.Size += is_helper ? 0 : size;
    }) && can_read;
    Sort(&out->Cheats);
    Sort(&by_hand.Placed);
    if (!by_hand.Placed.empty())
    {
        by_hand.Files = by_hand.Placed;
        by_hand.FileCount = by_hand.Files.size();
        // it has a folder already if giving it one was cut off
        std::erase_if(out->Mods, [](const Mod& mod) { return mod.Name.starts_with(ByHandName) && mod.FileCount == 0; });
        by_hand.Name = GetFreeName(*out);
        out->Mods.insert(out->Mods.begin(), std::move(by_hand));
    }
    // new ones go to the end, so that they don't change what the others do. files copied by hand were in use before them
    const auto get_place = [&](const Mod& mod)
    {
        return std::find_if(out->Order.begin(), out->Order.end(), [&](const std::string& name) { return IsSameName(name, mod.Name); });
    };
    std::stable_sort(out->Mods.begin(), out->Mods.end(), [&](const Mod& a, const Mod& b) { return get_place(a) < get_place(b); });
    return ok;
}

// without looking into its romfs if possible, that can take a while
static bool ReadHasByHand(u64 id, bool* out)
{
    const std::string folder = GetGameFolder(id);
    *out = false;
    bool can_read; // if not, it just counts too
    for (const char* root : Roots)
    {
        const EntryType type = GetType(folder + "/" + root);
        if (type == Entry_Unreadable)
            return false;
        std::vector<Entry> entries;
        if (type == Entry_Folder && !ReadFolder(folder + "/" + root, &entries))
            return false;
        const auto counts = [&](const Entry& entry) { return !IsIgnored(entry.Name) && !IsCheatHelper(folder + "/" + root + "/" + entry.Name, &can_read); };
        *out |= type == Entry_File || std::any_of(entries.begin(), entries.end(), counts);
    }
    GameMods game;
    if (*out && !ReadKaiMods(id, &game.KaiMods))
        return false;
    if (game.KaiMods.empty())
        return true;
    // all of it can be from kaimods
    const bool ok = Mods_Read(id, &game);
    *out = !game.Mods.empty();
    return ok;
}

static bool ReadGameEntry(u64 id, GameEntry& game)
{
    std::vector<std::string> names, patches;
    if (!ReadModNames(id, &names) || !ReadPlacedPatches(id, &patches))
        return false;
    for (const std::string& name : names)
    {
        const std::string folder = GetModFolder(id, name);
        const EntryType flag = GetType(folder + "/on.flag"), list = GetType(folder + "/moved.txt");
        if (flag == Entry_Unreadable || list == Entry_Unreadable)
            return false;
        game.Count++;
        game.OnCount += flag != Entry_None;
        game.NeedsMove |= flag == Entry_None && list != Entry_None;
        if (flag == Entry_None)
            continue;
        // the rest of its files, a new version, or those that another mod has too
        for (const char* root : Roots)
        {
            std::vector<Entry> files;
            const EntryType type = GetType(folder + "/" + root);
            if (type == Entry_Unreadable || (type == Entry_Folder && !ReadFolder(folder + "/" + root, &files)))
                return false;
            // the patches in exefs stay there
            const auto moves = [&](const Entry& file) { return file.IsFolder || (!IsIgnored(file.Name) && !IsExefsPatch(std::string(root) + "/" + file.Name)); };
            game.NeedsMove |= type == Entry_File || std::any_of(files.begin(), files.end(), moves);
        }
        Mod mod = { .Name = name };
        if (!ReadPatches(id, &mod))
            return false;
        for (const Patch& patch : mod.Patches)
        {
            game.NeedsMove |= !patch.IsSame;
            std::erase_if(patches, [&](const std::string& path) { return IsSameName(path, patch.Target); });
        }
    }
    game.NeedsMove |= !patches.empty();
    // then no mod has files there
    if (game.OnCount == 0 && (!game.NeedsMove || game.Count == 0))
        return ReadHasByHand(id, &game.HasByHand);
    return true;
}

bool Mods_FindGames(std::vector<GameEntry>* out)
{
    out->clear();
    std::vector<Entry> entries;
    std::vector<PatchFolder> patch_folders;
    if (!Overlay_OpenSdCard() || !ReadFolder(CONTENTS, &entries) || !ReadPatchFolders(&patch_folders))
        return false;
    std::vector<u64> ids;
    for (const Entry& entry : entries)
    {
        char* end;
        const u64 id = strtoul(entry.Name.c_str(), &end, 16);
        if (entry.IsFolder && entry.Name.size() == 16 && *end == 0)
            ids.push_back(id);
    }
    for (const PatchFolder& folder : patch_folders)
        if (std::find(ids.begin(), ids.end(), folder.Id) == ids.end())
            ids.push_back(folder.Id);
    for (const u64 id : ids)
    {
        GameEntry game = { .Id = id };
        game.CanRead = ReadGameEntry(id, game);
        game.NeedsMove |= !game.CanRead;
        if (game.Count != 0 || game.HasByHand || game.NeedsMove)
            out->push_back(game);
    }
    return true;
}

bool Mods_HasTooManyPatches()
{
    static constexpr int max_patches = 64, max_entries = 4 * max_patches;
    std::vector<Entry> folders, entries;
    // what can't be read is logged
    ReadFolder(KAIHEN "/exefs_patches", &folders);
    int patches = 0, count = folders.size();
    for (const Entry& folder : folders)
    {
        if (!folder.IsFolder || !ReadFolder(KAIHEN "/exefs_patches/" + folder.Name, &entries))
            continue;
        count += entries.size();
        patches += std::count_if(entries.begin(), entries.end(), [](const Entry& entry) { return !entry.IsFolder && IsPatch(entry.Name); });
    }
    return patches > max_patches || count > max_entries;
}

static std::string Trim(const std::string& text)
{
    static constexpr char spaces[] = " \t\n";
    const size_t start = text.find_first_not_of(spaces);
    return start == std::string::npos ? "" : text.substr(start, text.find_last_not_of(spaces) + 1 - start);
}

// kaimods writes line breaks like this
static std::string GetValue(std::string text)
{
    for (size_t at; (at = text.find("\\n")) != std::string::npos;)
        text.replace(at, 2, "\n");
    return Trim(text);
}

bool Mods_ReadDetails(u64 id, const Mod& mod, ModDetails* out)
{
    *out = {};
    std::vector<std::string> lines;
    const bool ok = mod.IsByHand || ReadLines(GetModFolder(id, mod.Name) + "/mod.ini", &lines);
    // some editors put this at the start of utf-8 files
    if (!lines.empty() && lines[0].starts_with("\xEF\xBB\xBF"))
        lines[0].erase(0, 3);
    for (const std::string& line : lines)
    {
        const size_t equals = line.find('=');
        if (equals == std::string::npos)
            continue;
        const std::string key = Trim(line.substr(0, equals)), value = GetValue(line.substr(equals + 1));
        if (IsSameName(key, "version"))
            out->Version = value;
        else if (IsSameName(key, "author"))
            out->Author = value;
        else if (IsSameName(key, "summary") || IsSameName(key, "description"))
            out->Description = value;
    }
    return ok;
}

std::vector<ModPlan> Mods_GetPlans(const GameMods& game)
{
    static const PathHashes images = Join({ HashPath("romfs.bin") }, { HashPath("romfs.bin/00") }), replace = { HashPath("romfs.replace") };
    std::vector<ModPlan> plans;
    plans.reserve(game.Mods.size());
    PathHashes taken; // by the mods above
    for (const Mod& mod : game.Mods)
    {
        ModPlan plan = { .Winner = -1 };
        // it's about the romfs.bin next to it, that of another mod can have less than the game needs
        if (HasCommon(taken, images))
            taken = Join(taken, replace);
        plan.BlockedBy = HasCommon(mod.Files, game.KaiMods) ? Blocker_KaiMods : HasCommon(mod.Files, game.Cheats) ? Blocker_Cheats : Blocker_None;
        plan.Used = plan.BlockedBy != Blocker_None ? GetWithout(mod.Placed, game.KaiMods) : GetWithout(mod.Files, taken);
        plan.UsesPatches = mod.IsWanted && (plan.BlockedBy == Blocker_None || !mod.Placed.empty());
        plan.PatchesChange = std::any_of(mod.Patches.begin(), mod.Patches.end(), [&](const Patch& patch) { return plan.UsesPatches ? !patch.IsSame : patch.IsThere; });
        if (plan.BlockedBy != Blocker_None)
            // kaimods deletes them from there, or puts ours back
            taken = Join(taken, mod.Placed);
        else if (!mod.IsWanted)
            plan.Leaving = mod.Placed;
        else
        {
            const PathHashes lost = GetCommon(mod.Files, taken);
            plan.Entering = GetWithout(mod.Own, taken);
            plan.Leaving = GetCommon(mod.Placed, taken);
            plan.LostCount = lost.size();
            int winners = 0;
            for (size_t i = 0; !lost.empty() && i < plans.size(); i++)
                if ((plans[i].BlockedBy != Blocker_None || game.Mods[i].IsWanted) && HasCommon(lost, plans[i].Used))
                {
                    plan.Winner = i;
                    if (++winners == 2)
                        break;
                }
            if (winners != 1)
                plan.Winner = -1;
            taken = Join(taken, mod.Files);
        }
        plans.push_back(std::move(plan));
    }
    return plans;
}

// adds lines to moved.txt
template<typename F> static bool WriteList(u64 id, const std::string& name, F&& write)
{
    const std::string path = GetModFolder(id, name) + "/moved.txt";
    FILE* f = fopen(path.c_str(), "a");
    if (f == nullptr)
        return LogFailure("write", path);
    // the last line can be cut off. no file name has a tab, so it marks that line
    bool ok = fputs("\t\n", f) != EOF;
    ok &= write(f);
    ok = fflush(f) == 0 && fsync(fileno(f)) == 0 && ok;
    ok = fclose(f) == 0 && ok;
    return (ok || LogFailure("write", path)) && Commit();
}

static bool ListEntering(u64 id, const std::string& name, const std::string& folder, const PathHashes& files)
{
    return WriteList(id, name, [&](FILE* f)
    {
        bool ok = true;
        return WalkFiles(folder, [&](const std::string& path, u64)
        {
            if (Contains(files, path))
                ok &= fprintf(f, "%s\n", path.c_str()) > 0;
        }) && ok;
    });
}

static bool WriteFlag(u64 id, const std::string& name, bool wanted)
{
    const std::string path = GetModFolder(id, name) + "/on.flag";
    if (!wanted)
        return Remove(path) && Commit();
    FILE* f = fopen(path.c_str(), "w");
    return ((f != nullptr && fclose(f) == 0) || LogFailure("write", path)) && Commit();
}

static bool SaveOrder(GameMods& game)
{
    std::vector<std::string> names;
    for (const Mod& mod : game.Mods)
        names.push_back(mod.Name);
    if (names == game.Order)
        return true;
    if (!MakeFolder(GetGameFolder(game.Id) + "/mods") || !WriteLines(GetGameFolder(game.Id) + "/mods/order.txt", names))
        return false;
    game.Order = std::move(names);
    return true;
}

// gives the files that were copied by hand a folder. they stay in place
static bool Adopt(GameMods& game, Mod& mod)
{
    // with the folder it could get another place in the order. without the flag its files would move there
    if (!SaveOrder(game) || !MakeFolder(GetModFolder(game.Id, mod.Name)) || !WriteFlag(game.Id, mod.Name, true) ||
        !ListEntering(game.Id, mod.Name, GetGameFolder(game.Id), mod.Placed))
        return false;
    mod.IsByHand = false;
    return true;
}

static bool SaveSets(u64 id, const std::vector<ModSet>& before, const std::vector<ModSet>& sets)
{
    const std::string folder = GetGameFolder(id) + "/mods/";
    bool ok = MakeFolder(folder);
    for (const ModSet& set : sets)
        if (std::find(before.begin(), before.end(), set) == before.end())
            ok &= WriteLines(folder + set.Name + SetEnding, set.Mods);
    for (const ModSet& set : before)
        if (std::none_of(sets.begin(), sets.end(), [&](const ModSet& other) { return IsSameName(other.Name, set.Name); }))
            ok &= Remove(folder + set.Name + SetEnding) && Remove(folder + set.Name + SetEnding + ".tmp") && Commit();
    return ok;
}

static bool SaveAllOff(const GameMods& game)
{
    const std::string path = GetGameFolder(game.Id) + "/mods/all-off.txt";
    if (game.AllOff.empty())
        return Remove(path) && Remove(path + ".tmp") && Commit();
    return MakeFolder(GetGameFolder(game.Id) + "/mods") && WriteLines(path, game.AllOff);
}

void Mods_Save(const GameMods& before, GameMods& game, std::vector<ModError>* errors)
{
    errors->assign(game.Mods.size(), ModError_None);
    const auto fail = [&] { errors->assign(game.Mods.size(), ModError_CantSave); };
    if (before.Sets != game.Sets && !SaveSets(game.Id, before.Sets, game.Sets))
        return fail();
    // it's needed until the mods are on again
    if (before.AllOff != game.AllOff && !game.AllOff.empty() && !SaveAllOff(game))
        return fail();
    // a new mod keeps its place from now on
    if (!SaveOrder(game))
        return fail();
    for (size_t i = 0; i < game.Mods.size(); i++)
    {
        Mod& mod = game.Mods[i];
        const auto old = std::find_if(before.Mods.begin(), before.Mods.end(), [&](const Mod& other) { return other.Name == mod.Name; });
        if (old->IsWanted == mod.IsWanted)
            continue;
        if ((mod.IsByHand && !Adopt(game, mod)) || !WriteFlag(game.Id, mod.Name, mod.IsWanted))
        {
            mod.IsWanted = old->IsWanted;
            (*errors)[i] = ModError_CantSave;
        }
    }
    if (!before.AllOff.empty() && game.AllOff.empty() && !SaveAllOff(game))
        fail();
}

static bool MakeFolders(const std::string& base, const std::string& path)
{
    for (size_t slash = path.find('/'); ; slash = path.find('/', slash + 1))
    {
        if (!MakeFolder(base + "/" + path.substr(0, slash)))
            return false;
        if (slash == std::string::npos)
            return true;
    }
}

enum Owner
{
    Owner_Nobody, // nothing in it that matters
    Owner_Mod,
    Owner_Shared,
    Owner_Unknown, // it failed
};

// moves those files that are in a folder with others. if all in it are among them, the folder is left to the caller
static Owner MoveShared(const PathHashes& files, const std::string& from, const std::string& to, const std::string& path, bool is_folder, bool keeps_existing, const std::function<bool()>& can_go_on)
{
    const auto get_owner = [&](const std::string& file) { return IsIgnored(file.substr(file.rfind('/') + 1)) ? Owner_Nobody : Contains(files, file) ? Owner_Mod : Owner_Shared; };
    if (!is_folder)
        return get_owner(path);
    bool has_own = false, has_shared = false;
    const auto count = [&](Owner owner)
    {
        has_own |= owner == Owner_Mod;
        has_shared |= owner == Owner_Shared;
    };
    std::vector<std::string> folders, moving;
    const bool ok = ReadFolder(from + "/" + path, [&](const FsDirectoryEntry& entry)
    {
        if (entry.type == FsDirEntryType_Dir)
            folders.push_back(entry.name);
        else
            count(get_owner(path + "/" + entry.name));
    });
    if (!ok)
        return Owner_Unknown;
    for (const std::string& name : folders)
    {
        const Owner owner = MoveShared(files, from, to, path + "/" + name, true, keeps_existing, can_go_on);
        if (owner == Owner_Unknown)
            return Owner_Unknown;
        if (owner == Owner_Mod)
            moving.push_back(name);
        count(owner);
    }
    if (!has_shared)
        return has_own ? Owner_Mod : Owner_Nobody;
    if (!has_own)
        return Owner_Shared;
    // only lists the names here, as most folders with thousands of files belong to one mod and don't get this far
    const auto add_files = [&](const FsDirectoryEntry& entry)
    {
        if (entry.type != FsDirEntryType_Dir && get_owner(path + "/" + entry.name) == Owner_Mod)
            moving.push_back(entry.name);
    };
    if (!MakeFolders(to, path) || !ReadFolder(from + "/" + path, add_files))
        return Owner_Unknown;
    for (const std::string& name : moving)
        if (const std::string child = "/" + path + "/" + name; !MoveInto(from + child, to + child, keeps_existing, can_go_on))
            return Owner_Unknown;
    return Owner_Shared;
}

static bool MoveFiles(const PathHashes& files, const std::string& from, const std::string& to, bool keeps_existing, const std::function<bool()>& can_go_on)
{
    for (const char* root : Roots)
    {
        const std::string source = from + "/" + root;
        const EntryType type = GetType(source);
        if (type == Entry_None)
            continue;
        const Owner owner = type == Entry_Unreadable ? Owner_Unknown : MoveShared(files, from, to, root, type == Entry_Folder, keeps_existing, can_go_on);
        if (owner == Owner_Unknown || (owner == Owner_Mod && !MoveInto(source, to + "/" + root, keeps_existing, can_go_on)))
            return false;
    }
    return true;
}

static ModError MoveOut(GameMods& game, Mod& mod, const PathHashes& leaving, const std::function<bool()>& can_go_on)
{
    if (mod.IsByHand && !Adopt(game, mod))
        return ModError_CantSave;
    // the file in the mod's folder is the newer one if it's in both
    const std::string folder = GetModFolder(game.Id, mod.Name);
    PathHashes in_place = leaving;
    for (const Mod& other : game.Mods)
    {
        if (&other == &mod)
            continue;
        // it isn't this mod's if it's still in its folder and another one put its own there
        in_place = GetWithout(in_place, GetCommon(other.Placed, mod.Own));
        // if one's folder is a copy of the other's, both list the same files. they stay with the one that is used
        if (other.IsWanted && (!mod.IsWanted || &other < &mod))
            in_place = GetWithout(in_place, GetWithout(other.Placed, other.Own));
    }
    if (!MoveFiles(in_place, GetGameFolder(game.Id), folder, true, can_go_on) || !ReadOwn(game.Id, &mod))
        return ModError_CantMove;
    const PathHashes placed = GetWithout(mod.Placed, leaving);
    // the list may only change once they are back
    const auto write_left = [&](FILE* f)
    {
        bool ok = true;
        for (const u64 hash : leaving)
            ok &= fprintf(f, "-%016lx\n", (unsigned long)hash) > 0;
        return ok;
    };
    if (!Commit() || !(placed.empty() ? Remove(folder + "/moved.txt") && Commit() : WriteList(game.Id, mod.Name, write_left)))
        return ModError_CantSave;
    mod.Placed = placed;
    mod.Files = Join(mod.Own, mod.Placed);
    const size_t missing = GetWithout(leaving, Join(mod.Own, mod.GetPatchHashes())).size();
    if (missing == 0)
        return ModError_None;
    Overlay_Log("%zu files of %s were gone", missing, folder.c_str());
    return ModError_Incomplete;
}

static ModError MoveIn(GameMods& game, Mod& mod, const PathHashes& entering, const std::function<bool()>& can_go_on)
{
    const std::string folder = GetModFolder(game.Id, mod.Name);
    // moving that one out failed
    for (const Mod& other : game.Mods)
        if (&other != &mod && HasCommon(other.Placed, entering))
        {
            Overlay_Log("files of %s are still in the way of %s", other.Name.c_str(), folder.c_str());
            return ModError_CantMove;
        }
    // the list can have them even if writing it failed
    mod.Placed = Join(mod.Placed, entering);
    if (!ListEntering(game.Id, mod.Name, folder, entering))
        return ModError_CantSave;
    if (!MoveFiles(entering, folder, GetGameFolder(game.Id), false, can_go_on))
        return ModError_CantMove;
    if (!Commit())
        return ModError_CantSave;
    mod.Own = GetWithout(mod.Own, entering);
    return ModError_None;
}

static bool RemovePatch(const std::string& path, const std::function<bool()>& can_go_on)
{
    if (!can_go_on() || !Remove(path))
        return false;
    // it can have others
    rmdir(path.substr(0, path.rfind('/')).c_str());
    return true;
}

static ModError RemovePatches(Mod& mod, const std::function<bool()>& can_go_on)
{
    for (Patch& patch : mod.Patches)
    {
        if (patch.IsThere && !RemovePatch(patch.Target, can_go_on))
            return ModError_CantMove;
        patch.IsThere = patch.IsSame = false;
    }
    return Commit() ? ModError_None : ModError_CantSave;
}

static ModError CopyPatches(u64 id, Mod& mod, const std::function<bool()>& can_go_on)
{
    for (Patch& patch : mod.Patches)
    {
        if (patch.IsSame)
            continue;
        const std::string folder = patch.Target.substr(0, patch.Target.rfind('/'));
        if (!can_go_on() || !MakeFolders(KAIHEN, folder.substr(strlen(KAIHEN "/"))) || !CopyFile(GetModFolder(id, mod.Name) + "/" + patch.Path, patch.Target))
            return ModError_CantMove;
        patch.IsThere = patch.IsSame = true;
    }
    return Commit() ? ModError_None : ModError_CantSave;
}

bool Mods_Move(GameMods& game, std::vector<ModError>* errors, const std::function<bool()>& can_go_on)
{
    errors->assign(game.Mods.size(), ModError_None);
    // being stopped looks like a failure to those that move, but no mod may be turned off for it
    bool was_stopped = false;
    const auto ask = [&] { return !(was_stopped = !can_go_on()); };
    // what fails is turned off, and then others can get their files back
    for (bool has_failed = true; has_failed;)
    {
        has_failed = false;
        // of a deleted mod, or an old version
        const std::vector<std::string> strays = std::exchange(game.Strays, {});
        for (const std::string& path : strays)
            if (!RemovePatch(path, ask) && was_stopped)
                return false;
        if (!strays.empty())
            Commit();
        const std::vector<ModPlan> plans = Mods_GetPlans(game);
        // those that leave make room for others
        for (size_t i = 0; i < plans.size(); i++)
        {
            Mod& mod = game.Mods[i];
            ModError error = ModError_None;
            // before its files, patched code can need them
            if (plans[i].PatchesChange && !plans[i].UsesPatches)
                error = RemovePatches(mod, ask);
            if (error == ModError_None && !plans[i].Leaving.empty())
                error = MoveOut(game, mod, plans[i].Leaving, ask);
            if (was_stopped)
                return false;
            if (error != ModError_None)
                (*errors)[i] = error;
        }
        for (size_t i = 0; i < plans.size(); i++)
        {
            Mod& mod = game.Mods[i];
            if (!mod.IsWanted)
                continue;
            ModError error = ModError_None;
            if (!plans[i].Entering.empty())
                error = MoveIn(game, mod, plans[i].Entering, ask);
            if (error == ModError_None && plans[i].PatchesChange && plans[i].UsesPatches)
                error = CopyPatches(game.Id, mod, ask);
            if (was_stopped)
                return false;
            if (error == ModError_None)
                continue;
            (*errors)[i] = error;
            // not half of it
            if (!WriteFlag(game.Id, mod.Name, false))
                return true;
            mod.IsWanted = false;
            has_failed = true;
        }
    }
    return true;
}
