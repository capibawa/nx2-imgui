#pragma once
#include <switch.h>

// by default on the core that the plugin started with. if it fails, there's nothing to close
inline Result StartThread(Thread* thread, void (*run)(void*), void* arg, size_t stack_size, int priority, int core = -2)
{
    Result rc = threadCreate(thread, run, arg, nullptr, stack_size, priority, core);
    if (R_FAILED(rc))
        return rc;
    rc = threadStart(thread);
    if (R_FAILED(rc))
        threadClose(thread);
    return rc;
}
