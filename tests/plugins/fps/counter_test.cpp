// shows the frames of a fake game to the counter, and reads them as the plugin does

#include "../../../plugins/fps/counter/main.cpp"
#include "../../check.h"
#include "game_stats.h"
#include <kaihen.h>
#include <math.h>
#include <sys/mman.h>
#include <algorithm>
#include <atomic>
#include <thread>

static u64 g_Ns = 10000000000;
alignas(0x1000) static u64 g_OtherData[0x200];
static bool g_IsOtherLocked;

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

// from inside of the game. where the data of another module is
Result svcQueryMemory(MemoryInfo* out, u32*, u64 address)
{
    const u64 start = (u64)g_OtherData, end = start + sizeof(g_OtherData);
    if (address < start)
        *out = { 0, start, 0, 0, 0 };
    else if (address < end)
        *out = { start, sizeof(g_OtherData), MemType_CodeMutable, 0, g_IsOtherLocked ? (u32)Perm_None : (u32)Perm_Rw };
    else
        *out = { end, -end, 0x10, 0, 0 };
    return 0;
}

// ---- the game's nvn and the sdk

static std::atomic<int> g_Shown;
static u64 g_Args[8];

static u64 ShowPicture(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h)
{
    g_Shown++;
    const u64 args[] = { a, b, c, d, e, f, g, h };
    memcpy(g_Args, args, sizeof(args));
    return 77;
}
static void* GetProcAddress(const NvnDevice*, const char* name)
{
    return strncmp(name, "nvnQueuePresentTexture", 22) == 0 ? (void*)ShowPicture : strcmp(name, "nvnQueueFlush") == 0 ? (void*)GetProcAddress : nullptr;
}
static void* Bootstrap(const char* name) { return strcmp(name, "nvnDeviceGetProcAddress") == 0 ? (void*)GetProcAddress : GetProcAddress(nullptr, name); }

static constexpr char PresentBufferName[] = "_ZN2nn2vi6detail17LayerNativeWindow13PresentBufferEv";
static void* g_BootstrapLink, * g_BufferLink; // null in games that don't have it
static bool  g_IsBufferLocked;

const char* Links_FindName(const char* part) { return g_BufferLink != nullptr && strstr(PresentBufferName, part) != nullptr ? PresentBufferName : nullptr; }
void Links_Replace(Link* links, int count, bool own_functions)
{
    for (Link* link = links; link < links + count; link++)
    {
        void*& slot = strcmp(link->Name, "nvnBootstrapLoader") == 0 ? g_BootstrapLink : g_BufferLink;
        if (slot == nullptr || !own_functions || (&slot == &g_BufferLink && g_IsBufferLocked))
            continue;
        link->Original = slot;
        slot = link->Replacement;
    }
}

static constexpr u64 First = 0x1000, Second = 0x2000, Native = 0x3000;
static Present g_Present, g_PresentSync;

// a new game, up to its main
static void StartGame(bool has_nvn, bool has_buffer)
{
    g_Counter = { .Version = FpsVersion };
    g_State = {};
    memset(g_ModuleData, 0, sizeof(g_ModuleData));
    memset(g_Presents, 0, sizeof(g_Presents));
    g_Bootstrap.Original = nullptr;
    g_BootstrapLink = has_nvn ? (void*)Bootstrap : nullptr;
    g_BufferLink = has_buffer ? (void*)ShowPicture : nullptr;
    g_Shown = 0;
    CounterInit();
}

static void AskForNvn()
{
    const auto bootstrap = (void* (*)(const char*))g_BootstrapLink;
    const auto get_address = (void* (*)(const NvnDevice*, const char*))bootstrap("nvnDeviceGetProcAddress");
    g_Present = (Present)get_address(nullptr, "nvnQueuePresentTexture");
    g_PresentSync = (Present)get_address(nullptr, "nvnQueuePresentTextureSync");
}

static void Show(int frames, u64 ns, u64 window = First)
{
    while (frames-- > 0)
    {
        g_Ns += ns;
        g_Present(1, window, 3, 4, 5, 6, 7, 8);
    }
}

// as if it was another game each time, or it would only search again after a while
static GameStats Read()
{
    static u64 pid;
    return GameStats_Read(++pid);
}

static void TestNvn()
{
    StartGame(false, false);
    Check(Read().State == GameStatsState_NoData && g_BootstrapLink == nullptr, "nothing is found in a game that can't be counted");
    StartGame(true, false);
    AskForNvn();
    const auto bootstrap = (void* (*)(const char*))g_BootstrapLink;
    const auto get_address = (void* (*)(const NvnDevice*, const char*))bootstrap("nvnDeviceGetProcAddress");
    Check(g_Present != ShowPicture && bootstrap("nvnQueuePresentTexture") == (void*)g_Present, "the game gets the counter both ways that it can ask for the function");
    Check(get_address(nullptr, "nvnQueueFlush") == (void*)GetProcAddress && get_address(nullptr, "nvnMissing") == nullptr && bootstrap("nvnMissing") == nullptr,
        "all others are its own, and a missing one stays missing");
    Check(Read().State == GameStatsState_NoData, "nobody finds the counter before it has counted something");

    Show(30, 16666667);
    Check(Read().State == GameStatsState_NoFrames, "the first second isn't shown as 0 fps");
    Show(100, 16666667);
    GameStats stats = Read();
    Check(stats.State == GameStatsState_Ok && stats.Fps == 60 && stats.FrameCount == 130 && stats.FrameTimeCount == 10 && fabsf(stats.FrameMs - 16.667f) < 0.01f, "the plugin reads 60 fps");
    const u64 args[] = { 1, First, 3, 4, 5, 6, 7, 8 };
    Check(g_Shown == 130 && memcmp(g_Args, args, sizeof(args)) == 0 && g_Present(1, First, 3, 4, 5, 6, 7, 8) == 77, "and the game's function gets each call as it is");
    Show(80, 33333333);
    Check(Read().Fps == 30, "and 30 fps after a change");
    Show(1, 50000000);
    stats = Read();
    Check(stats.FrameTimes[9] == 50 && fabsf(stats.FrameTimes[8] - 33.333f) < 0.01f, "the newest frame time is the last one");
    Show(400, 8333333);
    Check(Read().Fps == 120, "and 120 fps");

    g_Ns += 1500000000;
    Check(Read().State == GameStatsState_NoFrames, "a loading screen has no frame rate");
    Show(1, 1500000000);
    Check(Read().State == GameStatsState_NoFrames && g_Counter.Fps == 0, "nor has the first frame after it");
    Show(70, 16666667);
    Check(Read().Fps == 60, "after a second, it's back, without the time in between");

    const u64 count = g_Counter.FrameCount;
    for (int i = 0; i < 90; i++)
    {
        Show(1, 8333333, Second);
        Show(1, 8333333);
    }
    Check(Read().Fps == 60 && g_Counter.FrameCount == count + 90, "a second window doesn't double it");
    Show(200, 16666667, Second);
    Check(Read().Fps == 60 && g_Counter.FrameCount > count + 200, "but is counted once the first one is gone");

    Show(100, 16666667, Second);
    const u64 late = g_Counter.FrameCount;
    g_Ns--;
    g_Present(0, First, 0, 0, 0, 0, 0, 0);
    g_Ns++;
    Check(g_Counter.FrameCount == late, "a thread that took the time just before the last frame doesn't take over");
    const int shown = g_Shown;
    const u64 before = g_Counter.FrameCount;
    const auto run = [](Present present, u64 window)
    {
        for (int i = 0; i < 100000; i++)
            present(0, window, 0, 0, 0, 0, 0, 0);
    };
    std::thread first(run, g_Present, First), second(run, g_PresentSync, Second);
    first.join();
    second.join();
    Check(g_Shown == shown + 200000, "two threads at the same time lose none of the game's frames");
    Check(g_Counter.FrameCount == before + 100000 && g_Counter.Sequence % 2 == 0, "and all frames of the counted window are counted, but no others");
}

static void ShowBuffers(int frames, bool with_nvn)
{
    while (frames-- > 0)
    {
        g_Ns += 16666667;
        if (with_nvn)
            g_PresentSync(1, First, 3, 4, 5, 6, 7, 8);
        ((Present)g_BufferLink)(Native, 2, 3, 4, 5, 6, 7, 8);
    }
}

static void TestBuffers()
{
    StartGame(false, true);
    ShowBuffers(130, false);
    Check(Read().Fps == 60 && g_Shown == 130 && g_Args[0] == Native, "a game that doesn't use nvn is counted in the sdk");
    StartGame(true, true);
    AskForNvn();
    ShowBuffers(130, true);
    Check(Read().Fps == 60 && g_Counter.FrameCount == 130 && g_Shown == 260, "one that does isn't counted twice");
    g_IsBufferLocked = true;
    StartGame(true, true);
    g_IsBufferLocked = false;
    AskForNvn();
    Check(g_BufferLink == (void*)ShowPicture, "a locked link stays as it is");
    ShowBuffers(130, true);
    Check(Read().Fps == 60 && g_Counter.FrameCount == 130, "then the frames are counted in nvn");
}

static void TestLiteSalt()
{
    g_OtherData[0] = FpsMagic;
    StartGame(true, true);
    Check(g_BootstrapLink == (void*)Bootstrap && g_BufferLink == (void*)ShowPicture, "with lite salt in the game, all links stay as they are");
    g_OtherData[0] = 0;
    StartGame(true, true);
    g_OtherData[0] = FpsMagic;
    // it takes the links and calls the real functions, without us
    const Present ours = (Present)g_BufferLink;
    Check(ours != ShowPicture && g_Counter.Magic == 0, "if it starts after us, only its own counter can be found");
    AskForNvn();
    ShowBuffers(130, true);
    Check(g_Counter.Magic == 0 && g_Counter.FrameCount == 0 && g_Shown == 260, "also if we still get the frames");
    g_OtherData[0] = 0;
}

// the kernel does this with the memory that a game gives to a thread as its stack
static void TestLockedData()
{
    StartGame(true, false);
    g_IsOtherLocked = true;
    mprotect(g_OtherData, sizeof(g_OtherData), PROT_NONE);
    AskForNvn();
    Show(130, 16666667);
    Check(Read().Fps == 60, "data that nobody can read anymore isn't read");
    mprotect(g_OtherData, sizeof(g_OtherData), PROT_READ | PROT_WRITE);
    g_IsOtherLocked = false;
}

int main()
{
    TestLockedData();
    TestNvn();
    TestBuffers();
    TestLiteSalt();
    return CheckResult();
}
