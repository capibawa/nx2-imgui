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

static std::string GetIdText(u64 id)
{
    char text[17];
    snprintf(text, sizeof(text), "%016lx", (unsigned long)id);
    return text;
}

static bool ParseId(std::string_view text, u64* out)
{
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), *out, 16);
    return text.size() == 16 && parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}

// saves have the id of the first edition
static u64 GetSaveId(u64 id) { return (GetGameId(id) & ~EditionBits) | (0x01ul << 56); }

// for a game without a known id. no title has these
static u64 MakeId(const std::string& text)
{
    u64 hash = 0xcbf29ce484222325; // fnv-1a
    for (const char c : text)
        hash = (hash ^ (u8)c) * 0x100000001b3;
    return 0x01FF000000000000 | (hash & 0xFFFFFFFFF000);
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
    std::optional<std::string> direct;
    // or it would be another game each time this fails
    if (!ReadText(m_Sd, folder + "/direct.txt", &direct))
    {
        out->Swaps = Swap_Unknown;
        return;
    }
    out->Game = { .Name = name, .Tool = tool };
    unsigned long id = 0;
    int kind = 0;
    char title[256] = "";
    if (direct && sscanf(direct->c_str(), "%lx %d %255[^\r\n]", &id, &kind, title) >= 1)
        out->Game.Name = *title != 0 ? title : name;
    else if (u64 named = 0; ParseId(name, &named))
        id = named;
    out->Game.Id = id != 0 ? GetSaveId(id) : MakeId(folder);
    // what is in its own place has its own save, if none was swapped yet
    if (out->Swaps == Swap_Unknown && id != 0 && IsSameGame(GetGameId(id), out->Title))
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
    int has_kept = 0, is_swapped = 0, slot = 1;
    const int count = can_read ? sscanf(text->c_str(), "%63s %lx %d %lx %d %d", name, &folder, &has_kept, &title, &is_swapped, &slot) : 0;
    if (count < 3)
        return place;
    place.Folder = GetGameId(folder);
    place.Title = count >= 4 ? GetGameId(title) : place.Folder;
    place.HasKept = has_kept != 0;
    if (count >= 5)
        place.Swaps = is_swapped != 0 ? Swap_Yes : Swap_No;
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
        place.Swaps = is_swapped ? Swap_Yes : Swap_No;
    else if (slot.empty())
        place.Swaps = Swap_No; // only mods of an installed game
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
    m_CanReadState = ReadText(m_Sd, data + "/state.ini", &state) && m_CanReadState;
    m_IsSwitching = !ReadText(m_Sd, data + "/journal.ini", &journal) || journal;
    if (!state && !m_IsSwitching && m_CanReadState)
        return;
    m_Data = data;
    m_State = state.value_or("");
    ReadText(m_Sd, config + "/config.ini", &settings);
    const std::string user = settings ? FindValue(*settings, "play_user").value_or("") : "";
    AccountUid uid = {};
    // the bytes in the order they have in memory
    u8* bytes = (u8*)&uid;
    bool is_right = user.size() >= 2 * sizeof(uid);
    for (size_t i = 0; is_right && i < sizeof(uid); i++)
    {
        const auto parsed = std::from_chars(user.data() + 2 * i, user.data() + 2 * i + 2, bytes[i], 16);
        is_right = parsed.ec == std::errc{} && parsed.ptr == user.data() + 2 * i + 2;
    }
    if (is_right)
        m_PlayUser = uid;
}

// is_covered means that nx2-layered or nx2-flow has put what was there aside
Owner Owners::FindSeedSwap(u64 title, const AccountUid& user, bool is_covered) const
{
    const Owner itself, unknown = { .IsKnown = false, .Tool = "SeedSwap" };
    if (m_Data.empty() || (m_PlayUser && memcmp(&*m_PlayUser, &user, sizeof(user)) != 0))
        return itself;

    std::optional<std::string> active;
    bool is_host = IsSameGame(title, Seedsow);
    Config::Read(m_State.c_str(), [&](std::string_view name, std::string_view raw)
    {
        const std::string_view value = Config::Trim(raw);
        u64 id = 0;
        if (name == "active" ? IsSameGame(title, Seedsow) : name.starts_with("active.") && ParseId(name.substr(7), &id) && IsSameGame(id, title))
        {
            is_host = true;
            if (!active)
                active = value;
        }
        else if (name == "host" && ParseId(value, &id) && IsSameGame(id, title))
            is_host = true; // the first switch in it can have been cut off
        return true;
    });
    if (m_IsSwitching && is_host)
        return unknown;
    if (m_CanReadState && !active)
        return itself;

    // without the files of a game, seedswap takes it for the title itself too
    u64 program = 0;
    for (const u64 id : { title, (title & ~EditionBits) | Switch2 })
    {
        const char* end = is_covered ? ".kept" : "";
        if (!m_CanRead)
            return unknown;
        if (!HasFolder(id, end))
            continue;
        std::vector<FileEntry> files;
        if (R_FAILED(Files_List(m_Sd, Contents + ("/" + GetIdText(id)) + end, &files)))
            return unknown;
        const auto has = [&](const char* name) { return std::any_of(files.begin(), files.end(), [&](const FileEntry& file) { return strcasecmp(file.Name.c_str(), name) == 0; }); };
        if (has("exefs.nsp") && has("romfs.bin"))
            program = id;
    }
    if (program == 0)
        return itself;
    // files of a game, but it isn't known which one
    if (!m_CanReadState || !m_PlayUser || !active || active->empty() || *active == "seedsow" || active->starts_with("host-") || active->starts_with('.') || active->find('/') != std::string::npos)
        return unknown;

    std::optional<std::string> info;
    if (!ReadText(m_Sd, m_Data + "/games/" + *active + "/game.ini", &info))
        return unknown;
    const std::string text = info.value_or("");
    u64 id = 0;
    if (!ParseId(FindValue(text, "title_id").value_or(""), &id))
        ParseId(*active, &id);
    // its save isn't swapped then
    if (id != 0 && (id == program || ((id & EditionBits) == Switch2 && GetGameId(id) == program)))
        return itself;
    std::string name = FindValue(text, "name").value_or("");
    return { .Id = id != 0 ? GetSaveId(id) : MakeId("seedswap/" + *active), .Slot = "seedswap-" + *active, .Name = name.empty() ? *active : name, .Tool = "SeedSwap" };
}

Owner Owners::Find(u64 title, const AccountUid& user, int index) const
{
    title = GetGameId(title);
    const Place* swapped = nullptr;
    bool is_covered = false;
    for (const Place& place : m_Places)
    {
        const bool can_be = place.Title == 0 && (!m_CanRead || HasFolder(title) || HasFolder((title & ~EditionBits) | Switch2));
        if (!can_be && (place.Title == 0 || !IsSameGame(place.Title, title)))
            continue;
        // its files are moved back before the save is, so without them it's doing that. what was there before comes back then too
        const bool is_there = m_CanRead && HasFolder(place.Folder) && (!place.HasKept || HasFolder(place.Folder, ".kept"));
        // two of them can't both be right
        if (place.Swaps == Swap_Unknown || (place.Swaps == Swap_Yes && (!is_there || swapped != nullptr)))
            return { .IsKnown = false, .Tool = place.Game.Tool };
        if (place.Swaps == Swap_Yes)
            swapped = &place;
        is_covered = is_covered || is_there;
    }
    if (swapped != nullptr)
        return swapped->Game;
    return index == 0 ? FindSeedSwap(title, user, is_covered) : Owner();
}
