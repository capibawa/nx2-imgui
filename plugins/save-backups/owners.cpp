#include "owners.h"
#include "config.h"
#include "nx2-imgui/overlay.h"
#include "running_game.h"
#include "saves.h"
#include <algorithm>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>

static constexpr char Contents[] = "/kaihen/contents";
static constexpr u64  Seedsow = 0x0100EE5021C9E000; // seedswap has its own name for it
static constexpr u64  EditionBits = 0xFFul << 56, Switch2 = 0x04ul << 56;

// the same one for all editions, or a game would lose its backups when it's installed later
static u64 GetFirstEdition(u64 id) { return (GetGameId(id) & ~EditionBits) | (0x01ul << 56); }

static bool ParseId(std::string_view text, u64* out)
{
    return text.size() == 16 && Config::ParseWhole(text, out, 16);
}

// for a game without a known id. no title has these
static u64 MakeId(const std::string& text)
{
    u64 hash = 0xcbf29ce484222325; // fnv-1a
    for (const char c : text)
        hash = (hash ^ (u8)c) * 0x100000001b3;
    return 0x01FF000000000000 | (hash & 0xFFFFFFFFF000);
}

static bool HasName(const std::vector<FileEntry>& files, const char* name)
{
    return std::any_of(files.begin(), files.end(), [&](const FileEntry& file) { return strcasecmp(file.Name.c_str(), name) == 0; });
}

// false if it's there but can't be read
static bool ReadText(FsFileSystem* sd, const std::string& path, std::optional<std::string>* out)
{
    std::string text;
    const Result rc = Files_ReadText(sd, path, &text);
    if (R_SUCCEEDED(rc))
        *out = std::move(text);
    else if (rc != FsNotFound)
        Overlay_Log("can't read %s: 0x%x", path.c_str(), rc);
    return R_SUCCEEDED(rc) || rc == FsNotFound;
}

// seedswap writes a file as .new, deletes the old one and renames it. it reads .new too if that was cut off
static bool ReadSwapText(FsFileSystem* sd, const std::string& path, std::optional<std::string>* out)
{
    return ReadText(sd, path, out) && (*out || ReadText(sd, path + ".new", out));
}

// the first one, or none
static std::optional<std::string> FindValue(const std::string& text, std::string_view wanted)
{
    std::optional<std::string> found;
    Config::Read(text.c_str(), [&](std::string_view name, std::string_view value)
    {
        if (name == wanted && !found)
            found = Config::Trim(value);
        return true;
    });
    return found;
}

// of a save that wasn't swapped, although this game is in its title
static Owner GetReplaced(const Owner& game) { return { .Replaced = game.Name.empty() ? game.Tool : game.Name }; }

Owners::Owners(FsFileSystem* sd) : m_Sd(sd)
{
    std::vector<FileEntry> entries;
    const Result rc = Files_List(sd, Contents, &entries);
    m_CanRead = R_SUCCEEDED(rc) || rc == FsNotFound;
    if (!m_CanRead)
        Overlay_Log("can't read %s: 0x%x", Contents, rc);
    for (const FileEntry& entry : entries)
        if (entry.IsFolder)
            m_Folders.push_back(entry.Name);
    // an earlier version of nx2-layered had the other folder
    for (const std::optional<Place>& place : { ReadLayered("/nx2"), ReadLayered("/nx2-relink"), ReadFlow() })
        if (place)
            m_Places.push_back(*place);
    ReadSeedSwap();
}

bool Owners::HasFolder(u64 title, const char* end) const
{
    const std::string name = GetIdText(title) + end;
    return std::any_of(m_Folders.begin(), m_Folders.end(), [&](const std::string& folder) { return strcasecmp(folder.c_str(), name.c_str()) == 0; });
}

// ---- nx2-layered and nx2-flow

// home is the folder of the game, and slot the one of its save. both tools can use the same one
void Owners::ReadGame(const std::string& home, const std::string& slot, const char* tool, Place* out) const
{
    const auto get_path = [](const std::string& path) { return path.substr(path.starts_with("sdmc:") ? 5 : 0); };
    const std::string folder = get_path(home), name = folder.substr(folder.rfind('/') + 1);
    // nx2-flow writes info.txt, and nx2-layered direct.txt
    std::optional<std::string> info, direct;
    // or it would be another game each time this fails
    if (!ReadText(m_Sd, folder + "/info.txt", &info) || !ReadText(m_Sd, folder + "/direct.txt", &direct))
    {
        out->Swaps = Swap_Unknown;
        return;
    }
    out->Game = { .Name = info ? FindValue(*info, "title").value_or("") : "", .Tool = tool };
    u64 id = 0;
    if (info)
        ParseId(FindValue(*info, "title_id").value_or(""), &id);
    unsigned long direct_id = 0;
    int kind = 0;
    char title[256] = "";
    if (id == 0 && direct && sscanf(direct->c_str(), "%lx %d %255[^\r\n]", &direct_id, &kind, title) >= 1)
    {
        id = direct_id;
        if (out->Game.Name.empty())
            out->Game.Name = title;
    }
    if (id == 0)
        ParseId(name, &id);
    if (out->Game.Name.empty())
        out->Game.Name = name;
    out->Game.Id = id != 0 ? GetFirstEdition(id) : MakeId(folder);
    // a game in its own place keeps its own save, if the user hasn't chosen another one for that. with one, it's being swapped
    if (out->Swaps == Swap_Unknown && id != 0 && IsSameGame(GetGameId(id), out->Title) && !HasOwnSlot(std::string_view(tool) == "nx2-flow" ? "/nx2-flow/" + GetIdText(id) + "/game.cfg" : folder + "/donor.cfg"))
        out->Swaps = Swap_No;
    if (out->Swaps == Swap_Shared && id != 0 && IsSameGame(GetGameId(id), out->Title))
        out->Swaps = Swap_No;
    std::string key = get_path(slot);
    key.erase(0, key.find_first_not_of('/'));
    std::replace_if(key.begin(), key.end(), [](char c) { return c == '/' || c == ':' || c == '@'; }, '-');
    out->Game.Slot = key;
    // "save-lfs", or "save-lfs-2" and so on
    const size_t number = slot.rfind("save-lfs-");
    if (number != std::string::npos)
        out->Game.Tool += ", slot " + slot.substr(number + 9);
}

// of nx2-layered or nx2-flow
bool Owners::HasOwnSlot(const std::string& settings) const
{
    std::optional<std::string> text;
    if (!ReadText(m_Sd, settings, &text))
        return true;
    const std::string slot = text ? FindValue(*text, "selfsave").value_or("") : "";
    return !slot.empty() && slot != "0";
}

// "<name> <folder> <has kept> <title> <is swapped> <slot> <is on the sd card>". only the first three are there until the save was
// swapped, and also if a game is in its own place
std::optional<Owners::Place> Owners::ReadLayered(const std::string& root) const
{
    std::optional<std::string> text;
    const bool can_read = ReadText(m_Sd, root + "/.layered", &text);
    if (can_read && !text)
        return std::nullopt;
    Place place;
    char name[64] = "";
    unsigned long folder = 0, title = 0;
    int has_kept = 0, is_swapped = 0, slot = 1, is_on_card = 0;
    const int count = can_read ? sscanf(text->c_str(), "%63s %lx %d %lx %d %d %d", name, &folder, &has_kept, &title, &is_swapped, &slot, &is_on_card) : 0;
    if (count < 3)
        return place;
    place.Folder = GetGameId(folder);
    place.Title = count >= 4 ? GetGameId(title) : place.Folder;
    place.HasKept = has_kept != 0;
    if (count >= 5)
        place.Swaps = is_swapped != 0 ? Swap_Yes : is_on_card != 0 ? Swap_No : Swap_Shared;
    const std::string home = root + "/" + name;
    ReadGame(home, home + "/save-lfs" + (slot >= 2 && slot <= 9 ? "-" + std::to_string(slot) : ""), "nx2-layered", &place);
    // it was cut off, and not in its own place
    if (count == 4)
        place.Swaps = Swap_Unknown;
    return place;
}

// lines of "<name>\t<value>". the title is only there once the save was swapped, or if there was a reason not to
std::optional<Owners::Place> Owners::ReadFlow() const
{
    std::optional<std::string> text;
    const bool can_read = ReadText(m_Sd, "/nx2-flow/.layered", &text);
    if (can_read && !text)
        return std::nullopt;
    Place place;
    std::string home, slot, last;
    unsigned long folder = 0, title = 0;
    bool is_swapped = false;
    for (size_t at = 0; can_read && at < text->size();)
    {
        const size_t end = std::min(text->find_first_of("\r\n", at), text->size());
        const std::string line = text->substr(at, end - at);
        at = end + 1;
        const size_t tab = line.find('\t');
        if (tab == std::string::npos)
            continue;
        last = line.substr(0, tab);
        const std::string value = line.substr(tab + 1);
        if (last == "home")
            home = value;
        else if (last == "slot")
            slot = value;
        else if (last == "folder")
            folder = strtoul(value.c_str(), nullptr, 16);
        else if (last == "donor")
            title = strtoul(value.c_str(), nullptr, 16);
        else if (last == "kept")
            place.HasKept = value == "1";
        else if (last == "saves")
            is_swapped = value == "1";
    }
    if (home.empty() || folder == 0 || last != "romfs_dir")
        return place;
    place.Folder = GetGameId(folder);
    place.Title = title != 0 ? GetGameId(title) : place.Folder;
    if (title != 0)
        place.Swaps = is_swapped ? Swap_Yes : Swap_Shared; // it doesn't say if the game saves to the sd card
    // only mods of an installed game. home is the folder with its settings then
    else if (slot.empty() && !HasOwnSlot(home.substr(home.starts_with("sdmc:") ? 5 : 0) + "/game.cfg"))
        place.Swaps = Swap_No;
    ReadGame(home, slot, "nx2-flow", &place);
    return place;
}

// ---- seedswap

void Owners::ReadSeedSwap()
{
    std::vector<FileEntry> entries;
    const auto has_folder = [&](const char* path)
    {
        const Result rc = Files_List(m_Sd, path, &entries);
        m_CanReadState = m_CanReadState && (R_SUCCEEDED(rc) || rc == FsNotFound);
        return R_SUCCEEDED(rc);
    };
    // the old folder, if it's still the one in use
    const bool is_old = has_folder("/seedswap") && !entries.empty() && !has_folder("/config/seedswap");
    const std::string data = is_old ? "/seedswap" : "/switch/seedswap", config = is_old ? "/seedswap" : "/config/seedswap";
    std::optional<std::string> state, journal, settings;
    m_CanReadState = ReadSwapText(m_Sd, data + "/state.ini", &state) && m_CanReadState;
    m_IsSwitching = !ReadSwapText(m_Sd, data + "/journal.ini", &journal) || journal;
    if (!state && !m_IsSwitching && m_CanReadState)
        return;
    m_Data = data;
    m_HasState = state.has_value();
    m_State = state.value_or("");
    ReadSwapText(m_Sd, config + "/config.ini", &settings);
    const std::string user = settings ? FindValue(*settings, "play_user").value_or("") : "";
    AccountUid uid = {};
    // the bytes in the order they have in memory
    u8* bytes = (u8*)&uid;
    bool is_right = user.size() >= 2 * sizeof(uid);
    for (size_t i = 0; is_right && i < sizeof(uid); i++)
        is_right = Config::ParseWhole(std::string_view(user).substr(2 * i, 2), &bytes[i], 16);
    if (is_right)
        m_PlayUser = uid;
}

// seedswap renames the exefs folder that was there before its own game
static bool HasParked(const std::vector<FileEntry>& files) { return HasName(files, "exefs.nsp") && HasName(files, "exefs.host"); }

// is_covered means that nx2-layered or nx2-flow has a game there, and what was there before in .kept
Owner Owners::FindSeedSwap(u64 title, const AccountUid* user, bool is_covered) const
{
    const Owner itself, unknown = { .IsKnown = false, .Tool = "SeedSwap" };
    if (m_Data.empty())
        return itself;

    // the other edition can have a game too. its save isn't this one, but it's used if that edition has none
    std::optional<std::string> active, other;
    bool is_host = IsSameGame(title, Seedsow);
    Config::Read(m_State.c_str(), [&](std::string_view name, std::string_view raw)
    {
        const std::string_view value = Config::Trim(raw);
        u64 id = 0;
        if (name == "active" ? IsSameGame(title, Seedsow) : name.starts_with("active.") && ParseId(name.substr(7), &id) && IsSameGame(id, title))
        {
            is_host = true;
            std::optional<std::string>& found = (name == "active" ? Seedsow : GetGameId(id)) == title ? active : other;
            if (!found || found->empty())
                found = value;
        }
        else if (name == "host" && ParseId(value, &id) && IsSameGame(id, title))
            is_host = true; // the first switch in it can have been cut off
        return true;
    });
    const bool is_other = other && !other->empty() && (!active || active->empty());
    if (is_other || !active)
        active = other;
    const auto has_folder = [&](const char* end) { return HasFolder(title, end) || HasFolder((title & ~EditionBits) | Switch2, end); };
    // without a state, it isn't known for which title
    if (m_IsSwitching && (is_host || (!m_HasState && (!m_CanRead || has_folder("")))))
        return unknown;
    if (m_CanReadState && !active)
        return itself;

    // without any files of a game, seedswap takes it for the title itself too. with only some of them, it was cut off
    u64 program = 0;
    bool is_whole = false;
    for (const u64 id : { title, (title & ~EditionBits) | Switch2 })
    {
        if (!m_CanRead)
            return unknown;
        for (const char* end : { "", ".kept" })
        {
            if (!HasFolder(id, end) || (*end != 0 && !is_covered))
                continue;
            std::vector<FileEntry> files;
            if (R_FAILED(Files_List(m_Sd, Contents + ("/" + GetIdText(id)) + end, &files)))
                return unknown;
            // the other tool's files are there, but seedswap can put its own over them
            if (*end == 0 && is_covered && !HasParked(files))
                continue;
            const bool has_code = HasName(files, "exefs.nsp"), has_files = HasName(files, "romfs.bin");
            if (!has_code && !has_files && !HasName(files, "exefs.seedswap"))
                continue;
            program = id;
            is_whole = has_code && has_files;
            break;
        }
    }
    const bool is_named = active && !active->empty() && *active != "seedsow" && !active->starts_with("host-") && !active->starts_with('.') && active->find('/') == std::string::npos;
    // the title can have mods with one of these files
    if (program == 0 || (!is_whole && !is_named && m_CanReadState))
        return itself;
    // files of a game, but it isn't known which one
    if (!is_whole || !m_CanReadState || !is_named)
        return unknown;

    std::optional<std::string> info;
    if (!ReadSwapText(m_Sd, m_Data + "/games/" + *active + "/game.ini", &info))
        return unknown;
    const std::string text = info.value_or("");
    u64 id = 0;
    if (!ParseId(FindValue(text, "title_id").value_or(""), &id))
        ParseId(*active, &id);
    // its save isn't swapped then
    if (id != 0 && (id == program || ((id & EditionBits) == Switch2 && GetGameId(id) == program)))
        return itself;
    if (!m_PlayUser)
        return unknown;
    std::string name = FindValue(text, "name").value_or("");
    const Owner game = { .Id = id != 0 ? GetFirstEdition(id) : MakeId("seedswap/" + *active), .Slot = "seedswap-" + *active, .Name = name.empty() ? *active : name, .Tool = "SeedSwap" };
    // it only swaps the save of this user, but the others can start the game too
    return !is_other && user != nullptr && memcmp(&*m_PlayUser, user, sizeof(*user)) == 0 ? game : GetReplaced(game);
}

// the user can delete the files of the game, and the tools only notice that when they are opened again. there can be mods of the title
// or a game of seedswap since, but the tools never start a game without its code
bool Owners::IsGone(const Place& place) const
{
    if (!m_CanRead || !HasFolder(place.Folder))
        return m_CanRead;
    const std::string folder = Contents + ("/" + GetIdText(place.Folder));
    std::vector<FileEntry> files, code;
    if (R_FAILED(Files_List(m_Sd, folder, &files)))
        return false;
    // seedswap's code is always in this file. nx2-flow can have one too, but not for mods of an installed game
    if (HasName(files, "exefs.nsp") && !HasName(files, "exefs.seedswap") && place.Game.Tool.starts_with("nx2-flow") && !IsSameGame(GetGameId(place.Game.Id), place.Title))
        return false;
    // seedswap and mods can have other files in this folder
    return !HasName(files, "exefs") || (R_SUCCEEDED(Files_List(m_Sd, folder + "/exefs", &code)) && !HasName(code, "main"));
}

// both tools move the files of the game back before the save is, and also what was there before. so if they are gone, it's not clear
// which save is there. the folder itself can stay, with files that aren't from them
bool Owners::IsInPlace(const Place& place) const
{
    std::vector<FileEntry> files;
    if (!m_CanRead || !HasFolder(place.Folder) || (place.HasKept && !HasFolder(place.Folder, ".kept")) || R_FAILED(Files_List(m_Sd, Contents + ("/" + GetIdText(place.Folder)), &files)))
        return false;
    static constexpr const char* names[] = { "exefs", "exefs.nsp", "romfs", "romfs.bin", "romfs.layer.bin", "romfs.whole", "romfs.replace", "nx2.ini" };
    // an installed game with another save can have nothing in it
    return files.empty() || std::any_of(std::begin(names), std::end(names), [&](const char* name) { return HasName(files, name); });
}

Owner Owners::Find(u64 title, const AccountUid* user, int index) const
{
    title = GetGameId(title);
    const Place *swapped = nullptr, *shared = nullptr;
    bool is_covered = false;
    for (const Place& place : m_Places)
    {
        const bool can_be = place.Title == 0 && (!m_CanRead || HasFolder(title) || HasFolder((title & ~EditionBits) | Switch2));
        if (!can_be && (place.Title == 0 || !IsSameGame(place.Title, title)))
            continue;
        const bool is_there = IsInPlace(place);
        // two of them can't both be right
        if (place.Swaps == Swap_Unknown || (place.Swaps == Swap_Yes && (!is_there || swapped != nullptr)))
            return { .IsKnown = false, .Tool = place.Game.Tool };
        if (place.Swaps == Swap_Yes)
            swapped = &place;
        else if (place.Swaps == Swap_Shared && !IsGone(place))
            shared = &place;
        is_covered = is_covered || (is_there && !IsGone(place));
    }
    if (const Place* place = swapped != nullptr ? swapped : shared; place != nullptr)
    {
        std::vector<FileEntry> files;
        const Result rc = Files_List(m_Sd, Contents + ("/" + GetIdText(place->Folder)), &files);
        // seedswap can have put its game over it since
        const bool is_below = R_SUCCEEDED(rc) && HasParked(files);
        if ((R_FAILED(rc) && rc != FsNotFound) || (is_below && swapped != nullptr))
            return { .IsKnown = false, .Tool = "SeedSwap" };
        if (!is_below && swapped != nullptr && user != nullptr && place->Title == title)
            return place->Game;
        // in its own place, the game only gets another save for the users
        if (!is_below)
            return IsSameGame(GetGameId(place->Game.Id), title) ? Owner() : GetReplaced(place->Game);
    }
    return FindSeedSwap(title, index == 0 ? user : nullptr, is_covered);
}
