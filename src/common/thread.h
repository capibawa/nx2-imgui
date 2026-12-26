#pragma once
#include <switch.h>

// a thread in the game that only gets the time that the game leaves over. it doesn't have the sdk's thread data, so it
// can't call functions of the sdk. it never ends
inline Result StartIdleThread(void (*run)(void*), void* stack_end)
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
    const int priority = 63 - __builtin_clzll(priorities), core = 63 - __builtin_clzll(cores);
    Handle thread;
    rc = svcCreateThread(&thread, (void*)run, nullptr, stack_end, priority, core);
    if (R_FAILED(rc))
        return rc;
    // it also works on one core
    svcSetThreadCoreMask(thread, core, (u32)cores);
    rc = svcStartThread(thread);
    svcCloseHandle(thread);
    return rc;
}
