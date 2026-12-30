// for code in a game. finds the other modules by what they have at the start of their data
#pragma once
#include <switch.h>

static constexpr size_t ModuleDataSearchSize = 0x400; // homebrew has it a bit after the start

// calls use with the start of the data of each module, until it returns false
template<typename F> void ForEachModuleData(F&& use)
{
    MemoryInfo region = {};
    u32 page;
    for (u64 address = 0; R_SUCCEEDED(svcQueryMemory(&region, &page, address)); address = region.addr + region.size)
    {
        if (region.type == MemType_CodeMutable && (region.perm & Perm_R) != 0 && !use((const u64*)region.addr))
            return;
        if (region.addr + region.size <= address)
            return;
    }
}
