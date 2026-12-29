// kaihen loads this into the game, next to its code. it runs in every game, so it only counts: it has no thread, needs no memory
// and never makes the game wait

#include "../frame_counter.h"
#include "nx2-imgui/links.h"
#include <string.h>

struct NvnDevice;
struct NvnQueue;
struct NvnWindow;

extern "C"
{
    // the game's loader wants room for its own data about this file
    __attribute__((aligned(16))) u8 g_ModuleObject[0x400];
    void CounterInit();
}

__attribute__((section(".data.link"), used, aligned(64))) static FrameCounter g_Counter = { .Magic = FpsMagic, .Version = FpsVersion };

// only used by the thread that has the lock
static struct
{
    const NvnWindow* Window; // that is counted
    u64              SecondStart;
    u32              SecondFrames;
} g_State;

static void CountFrame(const NvnWindow* window, u64 now)
{
    FrameCounter& c = g_Counter;
    auto& s = g_State;
    const u64 second = armGetSystemTickFreq(), passed = now - c.LastFrameAt;
    const bool is_first = c.FrameCount == 0, has_paused = is_first || passed >= second;
    // a game with two would have twice as many. another one takes over when this one stops
    if (window != s.Window && !has_paused)
        return;
    s.Window = window;

    __atomic_store_n(&c.Sequence, c.Sequence + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    if (!is_first)
    {
        c.FrameTicks[c.NextFrameTick] = passed < UINT32_MAX ? passed : UINT32_MAX;
        c.NextFrameTick = (c.NextFrameTick + 1) % 10;
    }
    s.SecondFrames++;
    const u64 elapsed = now - s.SecondStart;
    if (has_paused)
        c.Fps = 0;
    else if (elapsed >= second)
        c.Fps = (s.SecondFrames * second + elapsed / 2) / elapsed;
    if (has_paused || elapsed >= second)
    {
        s.SecondStart = now;
        s.SecondFrames = 0;
    }
    __atomic_fetch_or(&c.Status, FpsStatus_Counting, __ATOMIC_RELAXED);
    c.WindowCount = 1;
    c.WindowFps[0] = c.Fps;
    c.FrameCount++;
    c.LastFrameAt = now;
    __atomic_store_n(&c.Sequence, c.Sequence + 1, __ATOMIC_RELEASE);
}

// ---- the game's nvn

// what the game would call without us
static void* (*g_DeviceGetProcAddress)(const NvnDevice*, const char* name);
static void  (*g_QueuePresentTexture)(NvnQueue*, NvnWindow*, int index);

static void OnQueuePresentTexture(NvnQueue* queue, NvnWindow* window, int index)
{
    // two threads can only be here at the same time with two windows, and only one of those is counted
    static bool lock;
    if (!__atomic_exchange_n(&lock, true, __ATOMIC_ACQUIRE))
    {
        CountFrame(window, armGetSystemTick());
        __atomic_store_n(&lock, false, __ATOMIC_RELEASE);
    }
    g_QueuePresentTexture(queue, window, index);
}

static void* OnDeviceGetProcAddress(const NvnDevice* device, const char* name);

// the game gets ours instead of these
static void* Replace(const char* name, void* function)
{
    if (function == nullptr || name == nullptr)
        return function;
    if (strcmp(name, "nvnDeviceGetProcAddress") == 0)
    {
        g_DeviceGetProcAddress = (decltype(g_DeviceGetProcAddress))function;
        return (void*)OnDeviceGetProcAddress;
    }
    if (strcmp(name, "nvnQueuePresentTexture") == 0)
    {
        g_QueuePresentTexture = (decltype(g_QueuePresentTexture))function;
        __atomic_fetch_or(&g_Counter.Status, FpsStatus_Asked, __ATOMIC_RELAXED);
        return (void*)OnQueuePresentTexture;
    }
    return function;
}

static void* OnDeviceGetProcAddress(const NvnDevice* device, const char* name) { return Replace(name, g_DeviceGetProcAddress(device, name)); }

static void* BootstrapLoader(const char* name);
static Link g_Link = { "nvnBootstrapLoader", (void*)BootstrapLoader, nullptr };
static void* BootstrapLoader(const char* name) { return Replace(name, ((decltype(&BootstrapLoader))g_Link.Original)(name)); }

// runs before the game's main
void CounterInit()
{
    Links_Replace(&g_Link, 1, true);
    if (g_Link.Original != nullptr)
        g_Counter.Status |= FpsStatus_Linked;
}
