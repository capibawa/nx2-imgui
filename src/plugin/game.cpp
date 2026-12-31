#include "nx2-imgui/game.h"
#include <algorithm>
#include <kaihen.h>
#include <stddef.h>
#include <string.h>

Result Game::Open(u64 pid)
{
    Result rc = Connected ? 0 : kaihenOpenProcessMemoryService(&Memory);
    if (R_FAILED(rc))
        return rc;
    Connected = true;
    rc = kaihenGetApplicationProcess(&Memory, pid, &Process);
    if (R_FAILED(rc))
        Disconnect(); // an old connection doesn't work anymore after kaihen was restarted
    return rc;
}

void Game::Close() { svcCloseHandle(Process); }

void Game::Disconnect()
{
    serviceClose(&Memory);
    Connected = false;
}

bool Game::Read(u64 address, void* out, size_t size)
{
    return R_SUCCEEDED(kaihenReadApplicationMemory(&Memory, Process, address, out, size));
}

bool Game::Write(u64 address, const void* data, size_t size)
{
    return R_SUCCEEDED(kaihenWriteApplicationMemory(&Memory, Process, address, data, size));
}

struct Region
{
    u64 Start, Size;
};

static Region GetRegion(Handle process, u32 address_id, u32 size_id)
{
    Region region;
    if (R_FAILED(svcGetInfo(&region.Start, address_id, process, 0)) || R_FAILED(svcGetInfo(&region.Size, size_id, process, 0)))
        return {};
    return region;
}

void Game::Walk(const std::function<bool(const MemoryInfo&)>& use)
{
    // no module is in these, and they can have thousands of entries
    const Region skipped[] =
    {
        GetRegion(Process, InfoType_HeapRegionAddress,  InfoType_HeapRegionSize),
        GetRegion(Process, InfoType_AliasRegionAddress, InfoType_AliasRegionSize),
        GetRegion(Process, InfoType_StackRegionAddress, InfoType_StackRegionSize),
    };
    MemoryInfo region = {};
    for (u64 address = 0;; address = region.addr + region.size)
    {
        for (const Region& skip : skipped)
            if (address - skip.Start < skip.Size)
                address = skip.Start + skip.Size;
        if (R_FAILED(kaihenQueryApplicationMemory(&Memory, Process, address, &region)) || region.addr + region.size <= address || !use(region))
            return;
    }
}

u64 Game::Find(u64 magic)
{
    u64 found = 0;
    Walk([&](const MemoryInfo& region)
    {
        // homebrew has it a bit after the start
        u64 words[0x400 / sizeof(u64)];
        if (region.type != MemType_CodeMutable || (region.perm & Perm_R) == 0 || !Read(region.addr, words, sizeof(words)))
            return true;
        for (size_t i = 0; found == 0 && i < sizeof(words) / sizeof(u64); i++)
            if (words[i] == magic)
                found = region.addr + i * sizeof(u64);
        return found == 0;
    });
    return found;
}

std::vector<GameModule> Game::FindModules()
{
    std::vector<GameModule> modules;
    Walk([&](const MemoryInfo& region)
    {
        const u64 end = region.addr + region.size;
        if (region.type == MemType_CodeStatic && (region.perm & Perm_X) != 0)
        {
            // changed code can be a region of its own
            if (modules.empty() || modules.back().CodeEnd != region.addr)
                modules.push_back({ region.addr, end, end, {} });
            else
                modules.back().CodeEnd = modules.back().End = end;
        }
        else if ((region.type == MemType_CodeStatic || region.type == MemType_CodeMutable) && !modules.empty() && modules.back().End == region.addr)
        {
            modules.back().End = end;
            if (region.type == MemType_CodeStatic && region.perm == Perm_R)
                modules.back().Constants.push_back(region);
        }
        return true;
    });
    return modules;
}

// the linker leaves a note with it, usually near the end
static std::vector<u8> FindId(Game& game, const MemoryInfo& region)
{
    struct Note
    {
        u32  NameSize, Size, Type;
        char Name[4];
        u8   Id[32];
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
            if (note.NameSize != 4 || note.Type != 3 || memcmp(note.Name, "GNU", 4) != 0 || note.Size == 0 || note.Size > sizeof(note.Id))
                continue;
            std::vector<u8> id(note.Id, note.Id + note.Size);
            while (!id.empty() && id.back() == 0)
                id.pop_back();
            return id;
        }
        end = start;
    }
    return {};
}

std::vector<u8> Game::ReadBuildId(const GameModule& module)
{
    for (const MemoryInfo& region : module.Constants)
        if (std::vector<u8> id = FindId(*this, region); !id.empty())
            return id;
    return {};
}
