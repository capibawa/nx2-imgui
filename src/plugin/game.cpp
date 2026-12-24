#include "nx2-imgui/game.h"
#include <kaihen.h>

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
