#include "install.h"
#include "overlay.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

// of an nso file. the id is the same for all versions of the helper, but the header also has hashes of the rest
static constexpr size_t HeaderSize = 0x100, IdOffset = 0x40, IdSize = 16;
static constexpr int SlotCount = 10;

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

    explicit Paths(u64 program_id)
    {
        snprintf(Folder, sizeof(Folder), "sdmc:/kaihen/contents/%016lx", (unsigned long)(program_id & ~0xFFFul));
        snprintf(CodeFolder, sizeof(CodeFolder), "%.45s/exefs", Folder);
        // not next to the others, kaihen would load it
        snprintf(Temporary, sizeof(Temporary), "%.45s/helper.tmp", Folder);
    }
    void GetSlot(int slot, char (&out)[96]) const { snprintf(out, sizeof(out), "%s/subsdk%d", CodeFolder, slot); }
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

// from the back, where mods don't replace files of the game
static int FindSlot(const Paths& paths, const HelperFile& helper, Slot wanted, char (&out)[96])
{
    for (int slot = SlotCount - 1; slot >= 0; slot--)
    {
        paths.GetSlot(slot, out);
        if (ReadSlot(out, helper) == wanted)
            return slot;
    }
    return -1;
}

bool Install_IsInstalled(u64 program_id, const HelperFile& helper)
{
    char path[96];
    return Overlay_OpenSdCard() && FindSlot(Paths(program_id), helper, Slot_Helper, path) >= 0;
}

// how many were removed, or -1
static int Remove(u64 program_id, const HelperFile& helper)
{
    const Paths paths(program_id);
    char path[96];
    int count = 0;
    while (FindSlot(paths, helper, Slot_Helper, path) >= 0 || FindSlot(paths, helper, Slot_OldHelper, path) >= 0)
    {
        Result commit = 0;
        if (remove(path) != 0 || R_FAILED(commit = fsdevCommitDevice("sdmc")))
        {
            Overlay_Log("can't remove %s: 0x%x", path, R_FAILED(commit) ? commit : fsdevGetLastResult());
            return -1;
        }
        count++;
    }
    if (FindSlot(paths, helper, Slot_Unreadable, path) >= 0)
    {
        Overlay_Log("can't read %s: 0x%x", path, fsdevGetLastResult());
        return -1;
    }
    return count;
}

int Install_RemoveAll(const HelperFile& helper)
{
    if (!Overlay_OpenSdCard())
        return -1;
    DIR* folder = opendir("sdmc:/kaihen/contents");
    if (folder == nullptr && errno == ENOENT)
        return 0;
    int games = 0;
    bool ok = folder != nullptr;
    while (folder != nullptr)
    {
        errno = 0;
        const dirent* entry = readdir(folder);
        if (entry == nullptr)
        {
            // the console also uses ENOENT for the end
            ok = ok && (errno == 0 || errno == ENOENT);
            closedir(folder);
            break;
        }
        const int count = Remove(strtoull(entry->d_name, nullptr, 16), helper);
        ok = ok && count >= 0;
        games += count > 0;
    }
    if (!ok)
        Overlay_Log("the helper may still be in some games");
    return ok ? games : -1;
}

bool Install_Add(u64 program_id, const HelperFile& helper)
{
    if (!Overlay_OpenSdCard() || Remove(program_id, helper) < 0)
        return false;
    const Paths paths(program_id);
    // if one of these fails, opening the file does too
    mkdir("sdmc:/kaihen/contents", 0777);
    mkdir(paths.Folder, 0777);
    mkdir(paths.CodeFolder, 0777);
    char path[96];
    if (FindSlot(paths, helper, Slot_Empty, path) < 0)
    {
        Overlay_Log("there is no free subsdk in %s", paths.CodeFolder);
        return false;
    }
    // a game doesn't start with a broken file
    if (!Overlay_ReplaceFile(path, paths.Temporary, helper.Data, helper.Size))
    {
        remove(paths.Temporary);
        return false;
    }
    if (ReadSlot(path, helper) != Slot_Helper)
    {
        Overlay_Log("%s is broken", path);
        remove(path);
        fsdevCommitDevice("sdmc");
        return false;
    }
    return true;
}
