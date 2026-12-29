// kaihen loads this into the game, next to its code. it runs in every game, so it only counts: it has no thread, needs no memory
// and never makes the game wait

#include "../frame_counter.h"
#include "nx2-imgui/links.h"
#include <initializer_list>
#include <string.h>

struct NvnDevice;

extern "C"
{
    // the game's loader wants room for its own data about this file
    __attribute__((aligned(16))) u8 g_ModuleObject[0x400];
    void CounterInit();
}

// the magic comes with the first frame. until then nobody finds this, also not if another counter took the game's links from us
__attribute__((section(".data.link"), used, aligned(64))) static FrameCounter g_Counter = { .Version = FpsVersion };

// ---- other counters, like lite salt. two would confuse those who read them, and lite salt would call us forever if we called it

// where the data of each module starts. they have their magic there
static const u64* g_ModuleData[64];

static void FindModuleData()
{
    int count = 0;
    MemoryInfo region = {};
    u32 page;
    for (u64 address = 0; count < 64 && R_SUCCEEDED(svcQueryMemory(&region, &page, address)); address = region.addr + region.size)
    {
        if (region.type == MemType_CodeMutable && (region.perm & Perm_R) != 0)
            g_ModuleData[count++] = (const u64*)region.addr;
        if (region.addr + region.size <= address)
            break;
    }
}

static bool HasOtherCounter()
{
    for (const u64* data : g_ModuleData)
    {
        // the game can take a part of its data away from itself, for the stack of a thread
        MemoryInfo region;
        u32 page;
        if (data == nullptr || R_FAILED(svcQueryMemory(&region, &page, (u64)data)) || (region.perm & Perm_R) == 0)
            continue;
        for (int i = 0; i < 0x400 / 8; i++)
            if (data + i != &g_Counter.Magic && __atomic_load_n(data + i, __ATOMIC_ACQUIRE) == FpsMagic)
                return true;
    }
    return false;
}

// ----

// only changed by the thread that has the lock
static struct
{
    u64  Window; // that is counted
    u64  SecondStart;
    u32  SecondFrames;
    bool IsOff;
} g_State;

// another thread can have counted a frame after this one took the time, so the difference can be negative
static bool HasPaused(u64 now)
{
    return (s64)(now - __atomic_load_n(&g_Counter.LastFrameAt, __ATOMIC_RELAXED)) >= (s64)armGetSystemTickFreq();
}

// a game with two windows would have twice as many frames, and one that draws with nvn shows each picture with two functions,
// which don't use the same window. another one takes over when this one stops
static bool IsCounted(u64 window, u64 now)
{
    return __atomic_load_n(&g_State.Window, __ATOMIC_RELAXED) == window || HasPaused(now);
}

static void CountFrame(u64 window, u64 now)
{
    FrameCounter& c = g_Counter;
    auto& s = g_State;
    const u64 second = armGetSystemTickFreq(), passed = now - c.LastFrameAt;
    const bool is_first = c.FrameCount == 0, has_paused = is_first || HasPaused(now);
    // all modules have started by now, also those that come after this one
    if (is_first && !s.IsOff)
        s.IsOff = HasOtherCounter();
    // another thread may have taken over just now
    if (s.IsOff || (window != s.Window && !has_paused))
        return;
    __atomic_store_n(&s.Window, window, __ATOMIC_RELAXED);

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
    c.Status = FpsStatus_Counting;
    c.WindowCount = 1;
    c.WindowFps[0] = c.Fps;
    c.FrameCount++;
    __atomic_store_n(&c.LastFrameAt, now, __ATOMIC_RELAXED);
    __atomic_store_n(&c.Sequence, c.Sequence + 1, __ATOMIC_RELEASE);
    if (is_first)
        __atomic_store_n(&c.Magic, FpsMagic, __ATOMIC_RELEASE);
}

// ---- the functions that show a picture

enum PresentFunction
{
    Present_Buffer, // the sdk calls it for each picture, whatever the game draws with
    Present_Texture,
    Present_TextureSync,
    Present_Count,
};

// more than any of them has, so that all arguments get to the real one
typedef u64 (*Present)(u64, u64, u64, u64, u64, u64, u64, u64);
static Present g_Presents[Present_Count]; // what the game would call without us

static void TryCountFrame(u64 window)
{
    const u64 now = armGetSystemTick();
    if (!IsCounted(window, now))
        return;
    // two threads can only be here at the same time while one of two windows takes over
    static bool lock;
    if (__atomic_exchange_n(&lock, true, __ATOMIC_ACQUIRE))
        return;
    CountFrame(window, now);
    __atomic_store_n(&lock, false, __ATOMIC_RELEASE);
}

template<PresentFunction Function> static u64 OnPresent(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h)
{
    TryCountFrame(Function == Present_Buffer ? a : b);
    return g_Presents[Function](a, b, c, d, e, f, g, h);
}

// ---- the game's nvn

static void* (*g_DeviceGetProcAddress)(const NvnDevice*, const char* name);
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
        g_Presents[Present_Texture] = (Present)function;
        return (void*)OnPresent<Present_Texture>;
    }
    if (strcmp(name, "nvnQueuePresentTextureSync") == 0)
    {
        g_Presents[Present_TextureSync] = (Present)function;
        return (void*)OnPresent<Present_TextureSync>;
    }
    return function;
}

static void* OnDeviceGetProcAddress(const NvnDevice* device, const char* name) { return Replace(name, g_DeviceGetProcAddress(device, name)); }

static void* BootstrapLoader(const char* name);
static Link g_Bootstrap = { "nvnBootstrapLoader", (void*)BootstrapLoader, nullptr };
static void* BootstrapLoader(const char* name) { return Replace(name, ((decltype(&BootstrapLoader))g_Bootstrap.Original)(name)); }

// ----

static void ReplacePresentBuffer()
{
    // PresentNativeWindowBuffer in nn::gs, or LayerNativeWindow::PresentBuffer in nn::vi. the rest of the names isn't always the same
    for (const char* part : { "PresentNativeWindowBuffer", "LayerNativeWindow13PresentBuffer" })
        if (const char* name = Links_FindName(part))
        {
            Link link = { name, (void*)OnPresent<Present_Buffer>, nullptr };
            Links_Replace(&link, 1, true);
            g_Presents[Present_Buffer] = (Present)link.Original;
            if (link.Original != nullptr)
                return;
        }
}

// runs before the game's main
void CounterInit()
{
    FindModuleData();
    if (HasOtherCounter())
        return;
    // the sdk has locked the links to the first one in some games, and not all games use nvn
    ReplacePresentBuffer();
    Links_Replace(&g_Bootstrap, 1, true);
}
