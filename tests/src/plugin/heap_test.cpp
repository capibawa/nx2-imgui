// grows and shrinks the heap of a plugin, with a fake console

#include "heap.h"
#include "../../check.h"
#include <errno.h>
#include <reent.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>
#include <sys/mman.h>

static constexpr size_t Step = 0x200000;

extern "C"
{
    size_t __nx_heap_size = 3 * Step;
    char* fake_heap_start;
    char* fake_heap_end;
    void __libnx_initheap();
}

static struct
{
    char*  Memory;
    size_t Size;
    int    Calls;
    bool   Fails;
    size_t Free, Left; // of the heap, and of the console
} g_Console;

// what the heap doesn't have can't be used
Result svcSetHeapSize(void** out, u64 size)
{
    auto& c = g_Console;
    c.Calls++;
    if (c.Fails || size % Step != 0)
        return 1;
    if (c.Memory == nullptr)
        c.Memory = (char*)mmap(nullptr, 16 * Step, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (size < c.Size)
        madvise(c.Memory + size, c.Size - size, MADV_DONTNEED);
    mprotect(c.Memory, 16 * Step, PROT_NONE);
    mprotect(c.Memory, size, PROT_READ | PROT_WRITE);
    c.Size = size;
    *out = c.Memory;
    return 0;
}
void diagAbortWithResult(Result) { abort(); }
u64 heapGetFreeSize() { return g_Console.Free; }
Result svcGetInfo(u64* out, u32 id, Handle, u64)
{
    *out = id == InfoType_TotalMemorySize ? g_Console.Size + g_Console.Left : g_Console.Size;
    return 0;
}

static _reent g_Reent;
static char* Move(ptrdiff_t change) { return (char*)_sbrk_r(&g_Reent, change); }
static bool IsFailed(const char* memory) { return memory == (char*)-1; }

int main()
{
    const auto& c = g_Console;
    __libnx_initheap();
    Check(c.Size == Step && fake_heap_start == c.Memory && fake_heap_end == c.Memory + Step, "it starts small");
    fake_heap_start += 64;
    char* start = Move(0);
    Check(start == c.Memory + 64, "malloc starts after what libounce took");

    Check(Move(Step - 64) == start && c.Size == Step && c.Calls == 1, "it doesn't grow before it has to");
    char* second = Move(1);
    Check(second == c.Memory + Step && c.Size == 2 * Step && fake_heap_end == c.Memory + 2 * Step, "it grows by 2 MB");
    memset(start, 1, second + 1 - start);

    Check(IsFailed(Move(2 * Step)) && g_Reent._errno == ENOMEM && Move(0) == second + 1, "it doesn't get larger than its maximum");
    Check(Move(2 * Step - 1) == second + 1 && c.Size == 3 * Step, "but as large");

    g_Console.Fails = true;
    Check(!IsFailed(Move(-(ptrdiff_t)Step)) && c.Size == 3 * Step, "it goes on if the console doesn't take memory back");
    g_Console.Fails = false;
    const int calls = c.Calls;
    Check(!IsFailed(Move(Step)) && c.Calls == calls, "and uses that memory again");
    Check(!IsFailed(Move(-(ptrdiff_t)(2 * Step))) && c.Size == Step && fake_heap_end == c.Memory + Step && start[0] == 1, "it gives back what is free at its end");

    char* end = Move(0);
    g_Console.Fails = true;
    Check(IsFailed(Move(Step)) && Move(0) == end && c.Size == Step, "malloc is told when the console has no memory left");
    g_Console.Fails = false;
    Check(Move(Step) == end && c.Size == 2 * Step, "and it can grow again later");

    g_Console.Free = 1000;
    g_Console.Left = Step - 1;
    Check(Heap_HasRoom(1000) && !Heap_HasRoom(1001), "there is only room in the heap if the console has nothing left");
    g_Console.Left = Step;
    Check(Heap_HasRoom(1001), "or more if it can grow");
    g_Console.Left = 2 * Step;
    Check(!Heap_HasRoom(1001 + Step), "but not above its maximum");
    __nx_heap_size = 4 * Step;
    Check(Heap_HasRoom(1000 + 2 * Step) && !Heap_HasRoom(1001 + 2 * Step), "by several steps at once if it's a lot");
    g_Console.Left = 2 * Step - 1;
    Check(Heap_HasRoom(1000 + Step) && !Heap_HasRoom(1001 + Step), "if the console has all of them");
    return CheckResult();
}
