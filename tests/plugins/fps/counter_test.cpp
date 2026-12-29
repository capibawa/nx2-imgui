// shows the frames of a fake game to the counter, and reads them as the plugin does

#include "../../../plugins/fps/counter/main.cpp"
#include "../../check.h"
#include "game_stats.h"
#include <kaihen.h>
#include <math.h>
#include <algorithm>
#include <atomic>
#include <thread>

static u64 g_Ns = 10000000000;
static std::atomic<int> g_Presents;
static NvnWindow* g_LastWindow;
static int g_LastIndex;

u64 armGetSystemTick() { return g_Ns; }
u64 armGetSystemTickFreq() { return 1000000000; }
u64 armTicksToNs(u64 tick) { return tick; }
Result svcCloseHandle(Handle) { return 0; }
Result svcGetInfo(u64* out, u32, Handle, u64) { *out = 0; return 0; }
void serviceClose(Service*) {}
Result kaihenOpenProcessMemoryService(Service*) { return 0; }
Result kaihenGetApplicationProcess(Service*, u64, Handle* out) { *out = 1; return 0; }
Result kaihenWriteApplicationMemory(Service*, Handle, u64, const void*, size_t) { return 1; }

Result kaihenQueryApplicationMemory(Service*, Handle, u64 address, MemoryInfo* out)
{
    const u64 start = (u64)&g_Counter;
    if (address < start)
        *out = { address, start - address, 0, 0, 0 };
    else if (address < start + 0x1000)
        *out = { start, 0x1000, MemType_CodeMutable, 0, Perm_R };
    else
        return 1;
    return 0;
}

Result kaihenReadApplicationMemory(Service*, Handle, u64 address, void* out, size_t size)
{
    // what is behind it in the game isn't here
    const u64 offset = address - (u64)&g_Counter;
    memset(out, 0, size);
    if (offset < sizeof(g_Counter))
        memcpy(out, (const u8*)&g_Counter + offset, std::min(size, sizeof(g_Counter) - offset));
    return 0;
}

// ---- the game's nvn

static void Present(NvnQueue*, NvnWindow* window, int index)
{
    g_Presents++;
    g_LastWindow = window;
    g_LastIndex = index;
}
static void Other() {}
static void* GetProcAddress(const NvnDevice*, const char* name)
{
    return strcmp(name, "nvnQueuePresentTexture") == 0 ? (void*)Present : strcmp(name, "nvnQueueFlush") == 0 ? (void*)Other : nullptr;
}
static void* Bootstrap(const char* name) { return strcmp(name, "nvnDeviceGetProcAddress") == 0 ? (void*)GetProcAddress : GetProcAddress(nullptr, name); }

static bool g_HasLink;
void Links_Replace(Link* links, int count, bool)
{
    if (g_HasLink && count == 1 && strcmp(links[0].Name, "nvnBootstrapLoader") == 0)
        links[0].Original = (void*)Bootstrap;
}

static NvnWindow* const g_First = (NvnWindow*)0x1000, * const g_Second = (NvnWindow*)0x2000;
static void (*g_Present)(NvnQueue*, NvnWindow*, int);

static void Show(int frames, u64 ns, NvnWindow* window = g_First)
{
    while (frames-- > 0)
    {
        g_Ns += ns;
        g_Present(nullptr, window, 1);
    }
}

int main()
{
    CounterInit();
    Check(g_Counter.Status == 0 && GameStats_Read(1).State == GameStatsState_NoFrames, "a game without nvn has no frames");
    g_HasLink = true;
    CounterInit();
    const auto bootstrap = (void* (*)(const char*))g_Link.Replacement;
    const auto get_address = (void* (*)(const NvnDevice*, const char*))bootstrap("nvnDeviceGetProcAddress");
    g_Present = (decltype(g_Present))get_address(nullptr, "nvnQueuePresentTexture");
    Check(g_Present != Present && bootstrap("nvnQueuePresentTexture") == (void*)g_Present, "the game gets the counter both ways that it can ask for the function");
    Check(get_address(nullptr, "nvnQueueFlush") == (void*)Other && get_address(nullptr, "nvnMissing") == nullptr && bootstrap("nvnMissing") == nullptr,
        "all others are its own, and a missing one stays missing");

    Show(30, 16666667);
    Check(GameStats_Read(1).State == GameStatsState_NoFrames, "the first second isn't shown as 0 fps");
    Show(100, 16666667);
    GameStats stats = GameStats_Read(1);
    Check(stats.State == GameStatsState_Ok && stats.Fps == 60 && stats.FrameCount == 130 && stats.FrameTimeCount == 10 && fabsf(stats.FrameMs - 16.667f) < 0.01f, "the plugin reads 60 fps");
    Check(g_Presents == 130 && g_LastWindow == g_First && g_LastIndex == 1, "and the game still shows all of its frames");
    Show(80, 33333333);
    Check(GameStats_Read(1).Fps == 30, "and 30 fps after a change");
    Show(1, 50000000);
    stats = GameStats_Read(1);
    Check(stats.FrameTimes[9] == 50 && fabsf(stats.FrameTimes[8] - 33.333f) < 0.01f, "the newest frame time is the last one");
    Show(400, 8333333);
    Check(GameStats_Read(1).Fps == 120, "and 120 fps");

    g_Ns += 1500000000;
    Check(GameStats_Read(1).State == GameStatsState_NoFrames, "a loading screen has no frame rate");
    Show(1, 1500000000);
    Check(GameStats_Read(1).State == GameStatsState_NoFrames && g_Counter.Fps == 0, "nor has the first frame after it");
    Show(70, 16666667);
    Check(GameStats_Read(1).Fps == 60, "after a second, it's back, without the time in between");

    const u64 count = g_Counter.FrameCount;
    for (int i = 0; i < 90; i++)
    {
        Show(1, 8333333, g_Second);
        Show(1, 8333333);
    }
    Check(GameStats_Read(1).Fps == 60 && g_Counter.FrameCount == count + 90, "a second window doesn't double it");
    Show(200, 16666667, g_Second);
    Check(GameStats_Read(1).Fps == 60 && g_Counter.FrameCount > count + 200, "but is counted once the first one is gone");

    const int presents = g_Presents;
    const auto run = [](NvnWindow* window)
    {
        for (int i = 0; i < 100000; i++)
            g_Present(nullptr, window, 0);
    };
    std::thread first(run, g_First), second(run, g_Second);
    first.join();
    second.join();
    Check(g_Presents == presents + 200000 && g_Counter.Sequence % 2 == 0, "two threads at the same time lose none of the game's frames");
    return CheckResult();
}
