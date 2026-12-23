#include "game.h"
#include <kaihen.h>

Result Game::Open(u64 pid)
{
    Result rc = kaihenOpenProcessMemoryService(&Memory);
    if (R_FAILED(rc))
        return rc;
    rc = kaihenGetApplicationProcess(&Memory, pid, &Process);
    if (R_FAILED(rc))
        serviceClose(&Memory);
    return rc;
}

void Game::Close()
{
    svcCloseHandle(Process);
    serviceClose(&Memory);
}

bool Game::Read(u64 address, void* out, size_t size)
{
    return R_SUCCEEDED(kaihenReadApplicationMemory(&Memory, Process, address, out, size));
}

bool Game::Write(u64 address, const void* data, size_t size)
{
    return R_SUCCEEDED(kaihenWriteApplicationMemory(&Memory, Process, address, data, size));
}

// no module is in these, and they can have thousands of entries
static u64 SkipRegion(Handle process, u64 address)
{
    static constexpr u32 regions[][2] =
    {
        { InfoType_HeapRegionAddress,  InfoType_HeapRegionSize },
        { InfoType_AliasRegionAddress, InfoType_AliasRegionSize },
        { InfoType_StackRegionAddress, InfoType_StackRegionSize },
    };
    for (const auto& [address_id, size_id] : regions)
    {
        u64 start, size;
        if (R_SUCCEEDED(svcGetInfo(&start, address_id, process, 0)) && R_SUCCEEDED(svcGetInfo(&size, size_id, process, 0)))
            if (address - start < size)
                return start + size;
    }
    return address;
}

u64 Game::Find(u64 magic)
{
    MemoryInfo region = {};
    for (u64 address = 0;; address = region.addr + region.size)
    {
        const u64 skipped = SkipRegion(Process, address);
        if (R_FAILED(kaihenQueryApplicationMemory(&Memory, Process, skipped, &region)) || region.addr + region.size <= address)
            return 0;
        if (region.type != MemType_CodeMutable || (region.perm & Perm_R) == 0)
            continue;
        // homebrew has it a bit after the start
        u64 words[0x400 / sizeof(u64)];
        if (Read(region.addr, words, sizeof(words)))
            for (size_t i = 0; i < sizeof(words) / sizeof(u64); i++)
                if (words[i] == magic)
                    return region.addr + i * sizeof(u64);
    }
}
