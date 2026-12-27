#include "heap.h"
#include <algorithm>
#include <errno.h>
#include <reent.h>
#include <switch.h>

extern "C"
{
    extern size_t __nx_heap_size;
    extern char* fake_heap_start;
    extern char* fake_heap_end;
}

static constexpr size_t StepSize = 0x200000; // the console only takes multiples of this

static char*  g_Start;
static char*  g_End; // of what malloc has
static size_t g_Size;

static Result Resize(size_t size)
{
    void* start;
    const Result rc = svcSetHeapSize(&start, size);
    if (R_FAILED(rc))
        return rc;
    g_Start = (char*)start;
    g_Size = size;
    fake_heap_end = g_Start + size;
    return 0;
}

// libounce calls this at the start, and would take all of it
extern "C" void __libnx_initheap()
{
    if (R_FAILED(Resize(std::min(StepSize, __nx_heap_size))))
        diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_HeapAllocFailed));
    fake_heap_start = g_Start;
}

// malloc gets its memory here, one thread at a time. heapGetFreeSize only asks where it ends, without malloc's lock.
// libounce's version never changes the size of the heap
extern "C" void* _sbrk_r(_reent* reent, ptrdiff_t change)
{
    // libounce can use some before malloc does
    if (g_End == nullptr)
        g_End = fake_heap_start;
    char* last = g_End;
    if (change == 0)
        return last;
    const size_t used = g_End - g_Start + change, wanted = std::max((used + StepSize - 1) / StepSize * StepSize, StepSize);
    if (wanted > g_Size && (wanted > __nx_heap_size || R_FAILED(Resize(wanted))))
    {
        reent->_errno = ENOMEM;
        return (void*)-1;
    }
    // if this fails, it only keeps more than it needs. another process can still use a part that it was shared with
    if (wanted < g_Size)
        (void)Resize(wanted);
    g_End = g_Start + used;
    return last;
}

bool Heap_HasRoom(size_t size)
{
    const size_t free = heapGetFreeSize();
    if (free >= size)
        return true;
    const size_t missing = (size - free + StepSize - 1) / StepSize * StepSize;
    u64 total, used;
    return g_Size + missing <= __nx_heap_size &&
           R_SUCCEEDED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) &&
           R_SUCCEEDED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)) && total >= used + missing;
}
