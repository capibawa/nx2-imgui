// kaihen loads this into the game, next to its code. slows the game down, speeds it up or pauses it, as the plugin says.
// the game asks the sdk for the time, and gets one that runs at another speed. only the game does: the sdk and its sound keep the
// real one. games compare it with nvn's time and with the pictures of the screen, so those have to follow.
// it has no thread and needs no memory

#include "../../../src/common/module_data.h"
#include "../../fps/frame_counter.h"
#include "../speed_link.h"
#include "nx2-imgui/links.h"
#include <algorithm>
#include <atomic>
#include <iterator>
#include <string.h>

extern "C"
{
    // the game's loader wants room for its own data about this file
    __attribute__((aligned(16))) u8 g_ModuleObject[0x400];
    void SpeedInit();
}

__attribute__((section(".data.link"), used, aligned(64))) static SpeedLink g_Link = { .Magic = SpeedMagic, .Version = SpeedVersion, .Command = { .Percent = SpeedNormal } };

// the plugin writes them at any time
static u32 Get(const u32& field) { return __atomic_load_n(&field, __ATOMIC_RELAXED); }

// in pictures of the screen, 60 per second
static constexpr s64 ScreenRate = 60;
static constexpr int MaxInterval = 10; // for a frame, or a game that is too slow couldn't be used at all
static constexpr int MaxNvnInterval = 4; // no game needs more, so who knows

static constexpr s64 NormalSpeed = 1000;
// some games hang if no time at all passes between two frames
static constexpr s64 PausedSpeed = 1;

// nn::oe::GetCurrentFocusState. null if the sdk doesn't have it
static int (*g_GetFocusState)();
static constexpr int FocusBackground = 3; // behind the home menu, but only in games that go on there. most are suspended

// the console wants the game to close. if that takes more than 15 seconds, it ends the game with an error
static std::atomic<bool> g_IsClosing;
static std::atomic<u32>  g_ReadMessages; // how often the game looked for messages from the console

static s64 GetSpeed()
{
    const s64 speed = Get(g_Link.Command.IsPaused) ? PausedSpeed : std::clamp<s64>(Get(g_Link.Command.Percent), 1, 1000) * NormalSpeed / 100;
    if (speed == NormalSpeed || g_IsClosing.load(std::memory_order_relaxed))
        return NormalSpeed;
    return g_GetFocusState != nullptr && g_GetFocusState() == FocusBackground ? NormalSpeed : speed;
}

// each frame starts a new line where the last one ended, so the time never jumps when the speed changes.
// the game reads the time on many threads, and none of them may wait for another one here
struct Clock
{
    s64 (*GetReal)() = nullptr; // the sdk's
    s64 PerSecond = 1;

    struct Line { std::atomic<s64> Real, Game, Speed = NormalSpeed; };
    Line             Lines[2]; // the game reads one while the other one changes
    std::atomic<u32> Current;
    std::atomic<s64> Last; // what the game got, 0 before it asks

    s64 GetTime(s64 real) const
    {
        while (true)
        {
            const u32 current = Current.load(std::memory_order_acquire);
            const Line& line = Lines[current % 2];
            const s64 start = line.Real.load(std::memory_order_relaxed), game = line.Game.load(std::memory_order_relaxed);
            const s64 speed = line.Speed.load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            if (Current.load(std::memory_order_relaxed) != current)
                continue;
            const s64 passed = real - start;
            // the first line starts when the console did, and that times the speed can be too large
            if (speed == NormalSpeed)
                return game + passed;
            // some games wait for a time to come before they show the next frame. if the time stood still, that would take forever
            // and if it was suspended for an hour, a fast game shouldn't think that it was four
            const s64 scaled = std::min(passed, speed < NormalSpeed ? PerSecond / 4 : PerSecond);
            return game + scaled * speed / NormalSpeed + (passed - scaled);
        }
    }

    // for the game
    s64 Get()
    {
        const s64 time = GetTime(GetReal());
        // another thread can be a bit ahead when the speed changes
        s64 last = Last.load(std::memory_order_relaxed);
        while (last < time && !Last.compare_exchange_weak(last, time, std::memory_order_relaxed)) {}
        return std::max(last, time);
    }

    // for each picture. skipped is in pictures of the screen, the game thinks that they were shown already
    void SetSpeed(s64 speed, int skipped)
    {
        const s64 real = GetReal(), game = GetTime(real) + skipped * PerSecond / ScreenRate;
        const u32 next = Current.load(std::memory_order_relaxed) + 1;
        Line& line = Lines[next % 2];
        std::atomic_thread_fence(std::memory_order_release);
        line.Real.store(real, std::memory_order_relaxed);
        line.Game.store(game, std::memory_order_relaxed);
        line.Speed.store(speed, std::memory_order_relaxed);
        Current.store(next, std::memory_order_release);
    }
};

// nothing would run their constructors
static constinit Clock g_Tick, g_Steady;

static s64 GetTick() { return g_Tick.Get(); }
static s64 GetSteady() { return g_Steady.Get(); }

static void SetClocks(s64 speed, int skipped = 0)
{
    g_Tick.SetSpeed(speed, skipped);
    // it may not work yet when the game starts
    if (g_Steady.Last != 0)
        g_Steady.SetSpeed(speed, skipped);
    __atomic_store_n(&g_Link.Status.HasClock, g_Tick.Last != 0 || g_Steady.Last != 0, __ATOMIC_RELAXED);
}

// ---- the messages that the game gets from the console

static bool OnTryPopMessage(u32* message);
static u32 OnPopMessage();
static void OnGetMessageEvent(void* event);
static Link g_MessageLinks[] =
{
    { "_ZN2nn2oe25TryPopNotificationMessageEPj", (void*)OnTryPopMessage, nullptr },
    { "_ZN2nn2oe22PopNotificationMessageEv", (void*)OnPopMessage, nullptr },
    { "_ZN2nn2oe27GetNotificationMessageEventEPNS_2os15SystemEventTypeE", (void*)OnGetMessageEvent, nullptr },
};
static std::atomic<bool> g_HasMessageEvent;

// that we read while the game was paused, and it still has to get. only one thread adds them, and one takes them
static u32              g_Kept[8];
static std::atomic<u32> g_KeptCount, g_TakenCount;

static u32 CheckMessage(u32 message)
{
    if (message == 4)
        g_IsClosing.store(true, std::memory_order_relaxed);
    return message;
}

static bool TakeMessage(u32* message)
{
    g_ReadMessages.fetch_add(1, std::memory_order_relaxed);
    const u32 taken = g_TakenCount.load(std::memory_order_relaxed);
    if (taken == g_KeptCount.load(std::memory_order_acquire))
        return false;
    *message = g_Kept[taken % std::size(g_Kept)];
    g_TakenCount.store(taken + 1, std::memory_order_release);
    return true;
}

// false if the game has to read them by itself. it can wait for an event, which is over once somebody has read them
static bool KeepMessages()
{
    const auto try_pop = (decltype(&OnTryPopMessage))g_MessageLinks[0].Original;
    if (try_pop == nullptr || g_HasMessageEvent.load(std::memory_order_relaxed))
        return false;
    u32 count = g_KeptCount.load(std::memory_order_relaxed), message;
    while (count - g_TakenCount.load(std::memory_order_acquire) < std::size(g_Kept) && try_pop(&message))
    {
        g_Kept[count++ % std::size(g_Kept)] = CheckMessage(message);
        g_KeptCount.store(count, std::memory_order_release);
    }
    return true;
}

static bool OnTryPopMessage(u32* message)
{
    if (TakeMessage(message))
        return true;
    const bool has_message = ((decltype(&OnTryPopMessage))g_MessageLinks[0].Original)(message);
    if (has_message)
        CheckMessage(*message);
    return has_message;
}

static u32 OnPopMessage()
{
    u32 message;
    if (TakeMessage(&message))
        return message;
    message = CheckMessage(((decltype(&OnPopMessage))g_MessageLinks[1].Original)());
    g_ReadMessages.fetch_add(1, std::memory_order_relaxed); // it waits until there is one
    return message;
}

static void OnGetMessageEvent(void* event)
{
    g_HasMessageEvent.store(true, std::memory_order_relaxed);
    ((decltype(&OnGetMessageEvent))g_MessageLinks[2].Original)(event);
}

// ---- the game's nvn

struct NvnDevice;
struct NvnWindow;

enum PresentFunction { Present_Texture, Present_TextureSync, Present_Count };
// more than any of them has, so that all arguments get to the real one. the second one is the window
typedef u64 (*Present)(u64, u64, u64, u64, u64, u64, u64, u64);

// what the game would call without us
static struct
{
    void*   (*DeviceGetProcAddress)(const NvnDevice*, const char* name);
    u64     (*DeviceGetTimestampInNanoseconds)(const NvnDevice*, const void* counter);
    u64     (*DeviceGetCurrentTimestampInNanoseconds)(const NvnDevice*);
    int     (*WindowGetPresentInterval)(const NvnWindow*);
    void    (*WindowSetPresentInterval)(NvnWindow*, int interval);
    Present Presents[Present_Count];
} g_Nvn;

// when the gpu was done, for example. if this was the real time, a game that was slowed down once would think that all its
// pictures are late, and stay at 30 fps
static u64 GetNvnTime(u64 ns) { return armTicksToNs(g_Tick.GetTime(armNsToTicks(ns))); }
static u64 OnDeviceGetTimestampInNanoseconds(const NvnDevice* device, const void* counter) { return GetNvnTime(g_Nvn.DeviceGetTimestampInNanoseconds(device, counter)); }
static u64 OnDeviceGetCurrentTimestampInNanoseconds(const NvnDevice* device) { return GetNvnTime(g_Nvn.DeviceGetCurrentTimestampInNanoseconds(device)); }

// many games move everything by the same amount in each frame, and don't ask for the time. for those, each frame has to stay
// on the screen for longer or shorter. returns for how many pictures of the screen
static int PaceFrame(int interval, s64 speed)
{
    static constexpr s64 one = 1000; // picture of the screen
    static s64 left; // of the last frames, so that 75% is right on average
    static u64 next;
    const u64 now = armGetSystemTick();
    if (Get(g_Link.Command.KeepsFrameRate) || speed == PausedSpeed || speed == NormalSpeed)
    {
        left = 0;
        next = now;
        return interval;
    }
    const s64 wanted = std::min(std::max(interval, 1) * one * NormalSpeed / speed, MaxInterval * one);
    next += wanted * armGetSystemTickFreq() / (ScreenRate * one);
    // more frames than the screen can show: with 0, the game doesn't wait for it, and the newest one is visible
    left = wanted < one ? 0 : left + wanted;
    const int real = (int)(left / one);
    left %= one;
    const bool screen_waits = real >= 1 && real <= MaxNvnInterval;
    if (!screen_waits && next > now)
        svcSleepThread(armTicksToNs(next - now));
    else
        next = now;
    return std::min(real, MaxNvnInterval);
}

static u64 g_RanAt; // the end of the last frame, or of the last wait in it

// the game can't make another frame before this returns
static void WaitWhilePaused(int interval)
{
    static u32 step_id;
    static int extra_steps;
    u64 woke_at = 0;
    u32 read_before = 0;
    while (GetSpeed() == PausedSpeed)
    {
        const u32 wanted = Get(g_Link.Command.StepId);
        if (wanted != step_id || extra_steps > 0)
        {
            extra_steps = std::max(extra_steps - 1, 0);
            step_id = wanted;
            // games that go by the clock wouldn't move otherwise
            SetClocks(PausedSpeed, std::max(interval, 1));
            return;
        }
        const u32 read = g_ReadMessages.load(std::memory_order_relaxed);
        svcSleepThread(1000000000 / ScreenRate);
        SetClocks(GetSpeed());
        const u64 now = armGetSystemTick(), second = armGetSystemTickFreq();
        if (now - g_RanAt > second / 2)
        {
            // the game was suspended, here or before it was paused, and may have to close now
            woke_at = now;
            read_before = read;
        }
        else if (woke_at != 0 && now - woke_at > second / 5)
        {
            // some games find out on another thread, but many only look between two frames
            if (g_ReadMessages.load(std::memory_order_relaxed) == read_before && !KeepMessages())
                extra_steps = 6;
            woke_at = 0;
        }
        g_RanAt = now;
    }
    extra_steps = 0;
    step_id = Get(g_Link.Command.StepId);
}

template<PresentFunction Function> static u64 OnPresent(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h)
{
    NvnWindow* window = (NvnWindow*)b;
    const s64 speed = GetSpeed();
    // before the wait. or at first, the clocks would go on at the last speed for all of a slow frame
    SetClocks(speed);
    const int interval = g_Nvn.WindowGetPresentInterval(window), screen_interval = PaceFrame(interval, speed);
    // only for this picture. what the game wants can change, and it can ask for it
    if (screen_interval != interval)
        g_Nvn.WindowSetPresentInterval(window, screen_interval);
    const u64 result = g_Nvn.Presents[Function](a, b, c, d, e, f, g, h);
    if (screen_interval != interval)
        g_Nvn.WindowSetPresentInterval(window, interval);
    __atomic_add_fetch(&g_Link.Status.FrameCount, 1, __ATOMIC_RELAXED);
    WaitWhilePaused(interval);
    g_RanAt = armGetSystemTick();
    return result;
}

static void* OnDeviceGetProcAddress(const NvnDevice* device, const char* name);

// the game gets ours instead of these. get finds other functions of nvn
template<typename F> static void* Replace(const char* name, void* function, F&& get)
{
    if (name == nullptr || function == nullptr)
        return function;
#define REPLACE(nvn_name) \
    if (strcmp(name, "nvn" #nvn_name) == 0) \
    { \
        g_Nvn.nvn_name = (decltype(g_Nvn.nvn_name))function; \
        return (void*)On##nvn_name; \
    }
    REPLACE(DeviceGetProcAddress)
    REPLACE(DeviceGetTimestampInNanoseconds)
    REPLACE(DeviceGetCurrentTimestampInNanoseconds)
#undef REPLACE
    const bool is_sync = strcmp(name, "nvnQueuePresentTextureSync") == 0;
    if (!is_sync && strcmp(name, "nvnQueuePresentTexture") != 0)
        return function;
    // ours needs these two
    g_Nvn.WindowGetPresentInterval = (decltype(g_Nvn.WindowGetPresentInterval))get("nvnWindowGetPresentInterval");
    g_Nvn.WindowSetPresentInterval = (decltype(g_Nvn.WindowSetPresentInterval))get("nvnWindowSetPresentInterval");
    if (g_Nvn.WindowGetPresentInterval == nullptr || g_Nvn.WindowSetPresentInterval == nullptr)
        return function;
    g_Nvn.Presents[is_sync ? Present_TextureSync : Present_Texture] = (Present)function;
    return is_sync ? (void*)OnPresent<Present_TextureSync> : (void*)OnPresent<Present_Texture>;
}

static void* OnDeviceGetProcAddress(const NvnDevice* device, const char* name)
{
    const auto get = [&](const char* n) { return g_Nvn.DeviceGetProcAddress(device, n); };
    return Replace(name, get(name), get);
}

static void* OnBootstrapLoader(const char* name);
static Link g_BootstrapLoader = { "nvnBootstrapLoader", (void*)OnBootstrapLoader, nullptr };

static void* OnBootstrapLoader(const char* name)
{
    const auto get = [](const char* n) { return ((decltype(&OnBootstrapLoader))g_BootstrapLoader.Original)(n); };
    return Replace(name, get(name), get);
}

// ----

// lite salt can take our function from the sdk for nvn's own one. then both would call each other forever.
// our own frame counter doesn't, and nobody can find it before the first frame
static bool HasOtherCounter()
{
    bool has_other = false;
    ForEachModuleData([&](const u64* data)
    {
        has_other = std::find(data, data + ModuleDataSearchSize / sizeof(u64), FpsMagic) != data + ModuleDataSearchSize / sizeof(u64);
        return !has_other;
    });
    return has_other;
}

// runs before the game's main
void SpeedInit()
{
    if (HasOtherCounter())
    {
        g_Link.Status.HasOtherCounter = true;
        return;
    }
    static constexpr char steady_clock[] = "_ZNSt3__16chrono12steady_clock3nowEv";
    g_Tick.GetReal = [] { return (s64)armGetSystemTick(); };
    g_Tick.PerSecond = armGetSystemTickFreq();
    g_Steady.GetReal = (s64 (*)())Links_Find(steady_clock); // in ns
    g_Steady.PerSecond = 1000000000;
    g_GetFocusState = (int (*)())Links_Find("_ZN2nn2oe20GetCurrentFocusStateEv");
    // the first one returns an object with only this number in it, which is the same for the caller
    Link links[] =
    {
        { "_ZN2nn2os13GetSystemTickEv", (void*)GetTick, nullptr },
        { "_ZN2nn2os20GetSystemTickOrderedEv", (void*)GetTick, nullptr },
        { "nnosGetSystemTick", (void*)GetTick, nullptr },
        { steady_clock, (void*)GetSteady, nullptr },
    };
    // without it, the link stays as it is
    Links_Replace(links, g_Steady.GetReal != nullptr ? 4 : 3, false);
    Links_Replace(g_MessageLinks, 3, false);
    Links_Replace(&g_BootstrapLoader, 1, true);
}
