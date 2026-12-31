#include "install.h"
#include "directory.h"
#include "game_id.h"
#include "nx2-imgui/overlay.h"
#include <errno.h>
#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

// of an nso file. the id is the same for all versions of the helper, but the header also has hashes of the rest
static constexpr size_t HeaderSize = 0x100, IdOffset = 0x40, IdSize = 16;

enum Slot
{
    Slot_Empty,
    Slot_Helper,
    Slot_OldHelper,
    Slot_Other, // from another mod
    Slot_Unreadable,
};

struct Paths
{
    char Folder[64], CodeFolder[64], Temporary[64];
    char ModFolder[96], ModCodeFolder[96]; // the helper is there while it's turned off

    explicit Paths(u64 program_id)
    {
        snprintf(Folder, sizeof(Folder), "sdmc:/kaihen/contents/%016lx", (unsigned long)GetGameId(program_id));
        snprintf(CodeFolder, sizeof(CodeFolder), "%.45s/exefs", Folder);
        // not next to the others, kaihen would load it
        snprintf(Temporary, sizeof(Temporary), "%.45s/helper.tmp", Folder);
        snprintf(ModFolder, sizeof(ModFolder), "%.45s/mods/Cheat Helper", Folder);
        snprintf(ModCodeFolder, sizeof(ModCodeFolder), "%.80s/exefs", ModFolder);
    }
};

static Slot ReadSlot(const char* path, const HelperFile& helper)
{
    FILE* f = fopen(path, "rb");
    if (f == nullptr)
        return errno == ENOENT ? Slot_Empty : Slot_Unreadable;
    u8 header[HeaderSize];
    const bool is_helper = fread(header, 1, sizeof(header), f) == sizeof(header) && memcmp(header, "NSO0", 4) == 0 &&
        memcmp(header + IdOffset, (const u8*)helper.Data + IdOffset, IdSize) == 0;
    const bool has_error = ferror(f) != 0;
    fclose(f);
    if (has_error)
        return Slot_Unreadable;
    if (!is_helper)
        return Slot_Other;
    return memcmp(header, helper.Data, sizeof(header)) == 0 ? Slot_Helper : Slot_OldHelper;
}

// from the back, where mods don't replace files of the game. most mods use the last one, so it's not the first here
static int FindSlot(const char* folder, const HelperFile& helper, Slot wanted, char (&out)[128], u32 skipped = 0)
{
    for (const int slot : { 8, 9, 7, 6, 5, 4, 3, 2, 1, 0 })
    {
        if (skipped >> slot & 1)
            continue;
        snprintf(out, sizeof(out), "%s/subsdk%d", folder, slot);
        if (ReadSlot(out, helper) == wanted)
            return slot;
    }
    return -1;
}

InstallState Install_GetState(u64 program_id, const HelperFile& helper)
{
    if (!Overlay_OpenSdCard())
        return Install_None;
    const Paths paths(program_id);
    char path[128];
    struct stat info;
    const bool is_mod = stat(paths.ModFolder, &info) == 0;
    snprintf(path, sizeof(path), "%s/on.flag", paths.ModFolder);
    const bool is_wanted = !is_mod || stat(path, &info) == 0;
    if (FindSlot(paths.CodeFolder, helper, Slot_Helper, path) >= 0)
        // or the mod plugin takes it away when the game is closed
        return is_wanted ? Install_Added : Install_Off;
    int slot = FindSlot(paths.ModCodeFolder, helper, Slot_Helper, path);
    const bool is_old = slot < 0;
    if (is_old)
        slot = FindSlot(paths.ModCodeFolder, helper, Slot_OldHelper, path);
    if (slot < 0)
        return Install_None;
    if (!is_wanted)
        return Install_Off;
    // the mod plugin puts it there when the game is closed, but not over a file of another mod
    snprintf(path, sizeof(path), "%s/subsdk%d", paths.CodeFolder, slot);
    if (ReadSlot(path, helper) != Slot_Empty)
        return Install_Blocked;
    return is_old ? Install_None : Install_Added;
}

// how many were removed, or -1
static int RemoveFrom(const char* folder, const HelperFile& helper)
{
    char path[128];
    int count = 0;
    bool can_read = true;
    for (int slot = 0; slot < 10; slot++)
    {
        snprintf(path, sizeof(path), "%s/subsdk%d", folder, slot);
        const Slot found = ReadSlot(path, helper);
        if (found == Slot_Unreadable)
        {
            Overlay_Log("can't read %s: 0x%x", path, fsdevGetLastResult());
            can_read = false;
        }
        if (found != Slot_Helper && found != Slot_OldHelper)
            continue;
        Result commit = 0;
        if (remove(path) != 0 || R_FAILED(commit = fsdevCommitDevice("sdmc")))
        {
            Overlay_Log("can't remove %s: 0x%x", path, R_FAILED(commit) ? commit : fsdevGetLastResult());
            return -1;
        }
        count++;
    }
    return can_read ? count : -1;
}

// a folder stays if there is something else in it
static void RemoveModFolder(const Paths& paths)
{
    char path[128];
    // the list first. without the flag, the mod plugin would turn it off
    for (const char* name : { "moved.txt", "on.flag", "mod.ini" })
    {
        snprintf(path, sizeof(path), "%s/%s", paths.ModFolder, name);
        if (remove(path) != 0 && errno != ENOENT)
            Overlay_Log("can't remove %s: 0x%x", path, fsdevGetLastResult());
    }
    rmdir(paths.ModCodeFolder);
    rmdir(paths.ModFolder);
    fsdevCommitDevice("sdmc");
}

// how many were removed, or -1
static int Remove(const Paths& paths, const HelperFile& helper)
{
    char list[128];
    snprintf(list, sizeof(list), "%s/moved.txt", paths.ModFolder);
    // first, or a power cut can leave a list with a file that's gone
    if (remove(list) != 0 && errno != ENOENT)
    {
        Overlay_Log("can't remove %s: 0x%x", list, fsdevGetLastResult());
        return -1;
    }
    const int in_use = RemoveFrom(paths.CodeFolder, helper);
    const int turned_off = in_use >= 0 ? RemoveFrom(paths.ModCodeFolder, helper) : -1;
    if (turned_off < 0)
        return -1;
    struct stat info;
    if (stat(paths.ModFolder, &info) == 0)
        RemoveModFolder(paths);
    return in_use + turned_off;
}

// a bit for each one that a mod has in its folder. the mod plugin can put it in place when the game is closed
static int GetSlotsOfMods(const Paths& paths, const HelperFile& helper)
{
    char folder[64];
    snprintf(folder, sizeof(folder), "%.45s/mods", paths.Folder);
    int slots = 0;
    const int error = ListDirectory(folder, [&](const dirent& entry)
    {
        if (slots < 0 || strcmp(entry.d_name, ".") == 0 || strcmp(entry.d_name, "..") == 0)
            return;
        char code[320], path[336];
        snprintf(code, sizeof(code), "%.50s/%.255s/exefs", folder, entry.d_name);
        const bool own = strcasecmp(code, paths.ModCodeFolder) == 0;
        for (unsigned slot = 0; slot < 10; slot++)
        {
            snprintf(path, sizeof(path), "%s/subsdk%u", code, slot);
            if (access(path, F_OK) != 0)
            {
                if (errno == ENOENT || errno == ENOTDIR)
                    continue;
                Overlay_Log("can't check %s: errno %d", path, errno);
                slots = -1;
                return;
            }
            // the old helper will be removed, but another file in its folder stays
            if (!own || ReadSlot(path, helper) == Slot_Other)
                slots |= 1 << slot;
        }
    });
    if (error && error != ENOENT)
    {
        Overlay_Log("can't list %s: errno %d", folder, error);
        return -1;
    }
    return slots;
}

static void GetListLine(int slot, char (&out)[32]) { snprintf(out, sizeof(out), "exefs/subsdk%d\n", slot); }

// if not, turning the mod off wouldn't take the helper away
static bool IsListed(const Paths& paths, int slot)
{
    char path[128], wanted[32], line[1024];
    GetListLine(slot, wanted);
    snprintf(path, sizeof(path), "%s/moved.txt", paths.ModFolder);
    FILE* f = fopen(path, "r");
    if (f == nullptr)
        return false;
    bool is_listed = false;
    while (!is_listed && fgets(line, sizeof(line), f) != nullptr)
        is_listed = strcmp(line, wanted) == 0;
    fclose(f);
    return is_listed;
}

// all files share the temporary one. if it's still there, it can be half of another file, and must not be put back as this one
static bool ReplaceFile(const Paths& paths, const char* path, const void* data, size_t size)
{
    if (remove(paths.Temporary) != 0 && errno != ENOENT)
    {
        Overlay_Log("can't remove %s: 0x%x", paths.Temporary, fsdevGetLastResult());
        return false;
    }
    const bool ok = Overlay_ReplaceFile(path, paths.Temporary, data, size);
    if (!ok)
        remove(paths.Temporary);
    return ok;
}

// the helper is in place already, and works without this too. the version can be null
static void AddModFolder(const Paths& paths, const char* version, int slot)
{
    char path[128], ini[256], list[32];
    const int length = snprintf(ini, sizeof(ini), "name=Cheat Helper\nauthor=capibawa\nsummary=Lets the cheat plugin search and edit the memory of this game.\n");
    if (version != nullptr)
        snprintf(ini + length, sizeof(ini) - length, "version=%s\n", version);
    GetListLine(slot, list);
    snprintf(path, sizeof(path), "%.45s/mods", paths.Folder);
    mkdir(path, 0777);
    mkdir(paths.ModFolder, 0777);
    // the list comes last. without the flag, the mod plugin would turn it off
    const struct { const char* Name; const char* Text; } files[] = { { "mod.ini", ini }, { "on.flag", "" }, { "moved.txt", list } };
    for (const auto& file : files)
    {
        snprintf(path, sizeof(path), "%s/%s", paths.ModFolder, file.Name);
        if (!ReplaceFile(paths, path, file.Text, strlen(file.Text)))
            return RemoveModFolder(paths);
    }
}

void Install_MakeMod(u64 program_id, const HelperFile& helper)
{
    if (!Overlay_OpenSdCard())
        return;
    const Paths paths(program_id);
    char path[128];
    int slot = FindSlot(paths.CodeFolder, helper, Slot_Helper, path);
    const char* version = slot >= 0 ? helper.Version : nullptr;
    // one of another build can work too, but it doesn't say which version it is
    if (slot < 0)
        slot = FindSlot(paths.CodeFolder, helper, Slot_OldHelper, path);
    // a listed one may have just been turned off, that has to stay so. next to one that isn't, there can be
    // another in the mod's folder, and the mod plugin would put that in place too
    if (slot >= 0 && !IsListed(paths, slot) && RemoveFrom(paths.ModCodeFolder, helper) >= 0)
        AddModFolder(paths, version, slot);
}

int Install_RemoveAll(const HelperFile& helper)
{
    if (!Overlay_OpenSdCard())
        return -1;
    int games = 0;
    bool ok = true;
    const int error = ListDirectory("sdmc:/kaihen/contents", [&](const dirent& entry)
    {
        if (strlen(entry.d_name) != 16 || strspn(entry.d_name, "0123456789abcdefABCDEF") != 16)
            return;
        const int count = Remove(Paths(strtoull(entry.d_name, nullptr, 16)), helper);
        ok = ok && count >= 0;
        games += count > 0;
    });
    if (!ok || (error && error != ENOENT))
    {
        Overlay_Log("the helper may still be in some games");
        return -1;
    }
    return games;
}

bool Install_Add(u64 program_id, const HelperFile& helper)
{
    if (!Overlay_OpenSdCard())
        return false;
    const Paths paths(program_id);
    const int skipped = GetSlotsOfMods(paths, helper);
    if (skipped < 0 || Remove(paths, helper) < 0)
        return false;
    // if one of these fails, opening the file does too
    mkdir("sdmc:/kaihen/contents", 0777);
    mkdir(paths.Folder, 0777);
    mkdir(paths.CodeFolder, 0777);
    char path[128];
    int slot = FindSlot(paths.CodeFolder, helper, Slot_Empty, path, skipped);
    if (slot < 0)
        slot = FindSlot(paths.CodeFolder, helper, Slot_Empty, path);
    if (slot < 0)
    {
        Overlay_Log("there is no free subsdk in %s", paths.CodeFolder);
        return false;
    }
    // a game doesn't start with a broken file
    if (!ReplaceFile(paths, path, helper.Data, helper.Size))
        return false;
    if (ReadSlot(path, helper) != Slot_Helper)
    {
        Overlay_Log("%s is damaged", path);
        remove(path);
        fsdevCommitDevice("sdmc");
        return false;
    }
    AddModFolder(paths, helper.Version, slot);
    return true;
}
