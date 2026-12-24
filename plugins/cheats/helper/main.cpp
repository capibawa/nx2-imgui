// kaihen loads this into the game, next to its code. the plugin can't reach the heap from outside

#include "search.h"

static constexpr s64 UpdateIntervalNs = 100000000;

extern "C"
{
    // the game's loader wants room for its own data about this file
    __attribute__((aligned(16))) u8 g_ModuleObject[0x400];
    void HelperInit();
}

__attribute__((section(".data.link"), used, aligned(64))) static CheatLink g_Link = { .Magic = CheatMagic, .Version = CheatVersion };
alignas(16) static u8 g_Stack[0x4000];

static void Run(void*)
{
    while (true)
    {
        Search_Update(&g_Link);
        svcSleepThread(UpdateIntervalNs);
    }
}

static Result StartThread()
{
    u64 cores, priorities;
    Result rc = svcGetInfo(&cores, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0);
    if (R_SUCCEEDED(rc))
        rc = svcGetInfo(&priorities, InfoType_PriorityMask, CUR_PROCESS_HANDLE, 0);
    if (R_FAILED(rc))
        return rc;
    cores &= 0xFF;
    if (cores == 0 || priorities == 0)
        return MAKERESULT(Module_Libnx, LibnxError_NotFound);
    // whatever the game leaves over
    const int priority = 63 - __builtin_clzll(priorities), core = 63 - __builtin_clzll(cores);
    Handle thread;
    rc = svcCreateThread(&thread, (void*)Run, nullptr, g_Stack + sizeof(g_Stack), priority, core);
    if (R_FAILED(rc))
        return rc;
    // it also works on one core
    svcSetThreadCoreMask(thread, core, (u32)cores);
    rc = svcStartThread(thread);
    svcCloseHandle(thread);
    return rc;
}

// runs before the game's main
void HelperInit() { g_Link.Status.Error = StartThread(); }
