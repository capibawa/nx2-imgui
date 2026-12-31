// kaihen loads this into the game, next to its code. slows the game down, speeds it up or pauses it, as the plugin says.
// the game asks the sdk for the time, and gets one that runs at another speed. so do the modules that come with it, but the sdk and
// its sound keep the real one. games compare it with nvn's time and with the pictures of the screen, so those have to follow.
// it has no thread and needs no memory

#include "../../../src/common/module_data.h"
#include "../../../src/common/present_link.h"
#include "../../fps/frame_counter.h"
#include "../speed_link.h"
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
static constexpr s64 OnePicture = 1000; // for parts of one
static constexpr int MaxInterval = 10; // for a frame, or a game that is too slow couldn't be used at all
static constexpr int MaxNvnInterval = 4; // no game needs more, so who knows

static constexpr s64 NormalSpeed = 1000;
// some games hang if no time at all passes between two frames
static constexpr s64 PausedSpeed = 1;

// nn::oe::GetCurrentFocusState. null if the sdk doesn't have it
static int (*g_GetFocusState)();
static constexpr int FocusBackground = 3; // behind the home menu, but only in games that go on there. most are suspended

// nn::oe::GetOperationMode. null if the sdk doesn't have it
static int (*g_GetOperationMode)();
static constexpr int OperationModeTv = 1;

static std::atomic<bool> g_HasNvn; // the game has shown a picture with it

static bool IsOnTv() { return g_GetOperationMode != nullptr && g_GetOperationMode() == OperationModeTv; }

// decided once for each frame, or the functions that the game calls until the next one wouldn't agree while the console is docked
static std::atomic<bool> g_PacesFrames;      // then the game's own wishes for the screen wait until it's over
static std::atomic<bool> g_IsFast;           // the frames are shorter than a picture of a screen with 60 hz
static std::atomic<bool> g_HasShortPictures; // the screen can show them for less than that
static std::atomic<bool> g_AsksScreen;       // for 120 hz. in switch 2 games also for vrr, which can change it to 120 hz too

// what the game asked the screen for, to give it back
static std::atomic<u32>  g_LayerInterval; // and the pictures per second in the lower half. 0 for none
static std::atomic<bool> g_Wants120Hz, g_WantsVrr;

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

    // for each picture. skipped is in parts of a picture of the screen, the game thinks that they were shown already
    void SetSpeed(s64 speed, s64 skipped)
    {
        const s64 real = GetReal(), game = GetTime(real) + skipped * PerSecond / (ScreenRate * OnePicture);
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

static void SetClocks(s64 speed, s64 skipped = 0)
{
    g_Tick.SetSpeed(speed, skipped);
    // it may not work yet when the game starts
    if (g_Steady.Last != 0)
        g_Steady.SetSpeed(speed, skipped);
}

// ---- the messages that the game gets from the console

static bool OnTryPopMessage(u32* message);
static u32 OnPopMessage();
static void* OnGetMessageEvent();
static Link g_MessageLinks[] =
{
    { "_ZN2nn2oe25TryPopNotificationMessageEPj", (void*)OnTryPopMessage, nullptr },
    { "_ZN2nn2oe22PopNotificationMessageEv", (void*)OnPopMessage, nullptr },
    { "_ZN2nn2oe27GetNotificationMessageEventEv", (void*)OnGetMessageEvent, nullptr },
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

static void* OnGetMessageEvent()
{
    g_HasMessageEvent.store(true, std::memory_order_relaxed);
    return ((decltype(&OnGetMessageEvent))g_MessageLinks[2].Original)();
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

// of a frame at the normal speed, in parts of a picture of the screen
static s64 GetLength(FrameRate rate, int interval)
{
    switch (rate)
    {
        case FrameRate_30:  return OnePicture * 2;
        case FrameRate_40:  return OnePicture * 3 / 2;
        case FrameRate_60:  return OnePicture;
        case FrameRate_120: return OnePicture / 2;
        default:            break;
    }
    // if the game sets both, only this one counts
    if (const u32 own = g_LayerInterval; own != 0)
        return (own >> 16) * ScreenRate * OnePicture / (own & 0xFFFF);
    return std::max(interval, 1) * OnePicture;
}

// many games move everything by the same amount in each frame, and don't ask for the time. for those, each frame has to stay
// on the screen for longer or shorter. returns for how many pictures of the screen
static int PaceFrame(FrameRate rate, int interval, s64 length, s64 speed, bool has_intervals)
{
    static s64 left; // of the last frames, so that 75% is right on average
    static u64 next;
    const u64 now = armGetSystemTick();
    if (Get(g_Link.Command.KeepsFrameRate) || speed == PausedSpeed)
        speed = NormalSpeed;
    const bool paces = rate != FrameRate_Own || speed != NormalSpeed, can_ask = g_HasNvn && !Get(g_Link.Status.IsOnTv);
    const s64 wanted = std::min(length * NormalSpeed / speed, MaxInterval * OnePicture);
    g_PacesFrames = paces;
    g_IsFast = paces && wanted < OnePicture;
    g_AsksScreen = can_ask && (rate >= FrameRate_40 || g_IsFast);
    g_HasShortPictures = (g_IsFast || rate == FrameRate_40) && (can_ask || g_Wants120Hz);
    if (!paces)
    {
        left = 0;
        next = now;
        return interval;
    }
    next += wanted * armGetSystemTickFreq() / (ScreenRate * OnePicture);
    // more frames than a screen with 60 hz can show, or 40, which doesn't fit its pictures: with 0, the game doesn't wait for
    // it, and the newest one is visible
    left = g_IsFast || rate == FrameRate_40 ? 0 : left + wanted;
    const int real = (int)(left / OnePicture);
    left %= OnePicture;
    const bool screen_waits = has_intervals && real >= 1 && real <= MaxNvnInterval;
    if (!screen_waits && next > now)
        svcSleepThread(armTicksToNs(next - now));
    else
        next = now;
    return std::min(real, MaxNvnInterval);
}

// the console shows games of the first switch at most 60 times per second, also with an interval of 0. its code for them can
// ask for more with another function, which takes the pictures per second too
static u64 OnSetSwapInterval(void* layer, int interval);
static Link g_SwapInterval = { "_ZN2nn2vi6detail13InternalLayer34SetNextSwapIntervalForNativeWindowEi", (void*)OnSetSwapInterval, nullptr };
static u64 (*g_SetExtendedSwapInterval)(void* layer, int interval, int rate); // null if there is none

static u64 OnSetSwapInterval(void* layer, int interval)
{
    if (interval == 0 && g_HasShortPictures && g_SetExtendedSwapInterval != nullptr)
        return g_SetExtendedSwapInterval(layer, 1, 120);
    return ((decltype(&OnSetSwapInterval))g_SwapInterval.Original)(layer, interval);
}

// ---- the screen

// it only has 60 hz unless somebody asks for more. then a game stays at 60 fps, or at 30 if its frames take a bit longer than
// a picture of the screen. the sdk of switch 2 games can ask for 120 hz and vrr
struct NnDisplay;
struct NnLayer;
struct NnEvent;

static u64 OnCreateLayer(NnLayer** out, NnDisplay* display);
static u64 OnCreateSizedLayer(NnLayer** out, NnDisplay* display, int width, int height);
static u64 OnCreateLayerWithSettings(NnLayer** out, NnDisplay* display, const void* settings);
static u64 OnSetLayerInterval(NnLayer* layer, int interval, int rate);
static u64 OnClearLayerInterval(NnLayer* layer);
static u64 OnSet120Hz(NnDisplay* display, bool on);
static u64 OnSetVrr(NnDisplay* display, bool on);
static u64 OnGetRefreshRate(int* rate, const NnDisplay* display);
static u64 OnGetVariableRefreshRate(int* rate, bool* is_variable, const NnDisplay* display);
static u64 OnGetVsyncEvent(NnEvent* event, NnDisplay* display);
enum { Vi_CreateLayer, Vi_CreateSizedLayer, Vi_CreateLayerWithSettings, Vi_SetLayerInterval, Vi_ClearLayerInterval, Vi_Set120Hz, Vi_SetVrr, Vi_GetRefreshRate, Vi_GetVariableRefreshRate, Vi_GetVsyncEvent, Vi_Count };
// the original is also there if the game doesn't use it, and null if the sdk doesn't have it
static Link g_ViLinks[Vi_Count] =
{
    { "_ZN2nn2vi11CreateLayerEPPNS0_5LayerEPNS0_7DisplayE", (void*)OnCreateLayer, nullptr },
    { "_ZN2nn2vi11CreateLayerEPPNS0_5LayerEPNS0_7DisplayEii", (void*)OnCreateSizedLayer, nullptr },
    { "_ZN2nn2vi11CreateLayerEPPNS0_5LayerEPNS0_7DisplayEPKNS0_21LayerCreationSettingsE", (void*)OnCreateLayerWithSettings, nullptr },
    { "_ZN2nn2vi28SetLayerExtendedSwapIntervalEPNS0_5LayerEii", (void*)OnSetLayerInterval, nullptr },
    { "_ZN2nn2vi30ClearLayerExtendedSwapIntervalEPNS0_5LayerE", (void*)OnClearLayerInterval, nullptr },
    { "_ZN2nn2vi36SetDisplay120HzRefreshRateCapabilityEPNS0_7DisplayEb", (void*)OnSet120Hz, nullptr },
    { "_ZN2nn2vi23SetDisplayVrrCapabilityEPNS0_7DisplayEb", (void*)OnSetVrr, nullptr },
    { "_ZN2nn2vi30QueryDisplayCurrentRefreshRateEPNS0_11RefreshRateEPKNS0_7DisplayE", (void*)OnGetRefreshRate, nullptr },
    { "_ZN2nn2vi30QueryDisplayCurrentRefreshRateEPNS0_11RefreshRateEPbPKNS0_7DisplayE", (void*)OnGetVariableRefreshRate, nullptr },
    { "_ZN2nn2vi20GetDisplayVsyncEventEPNS_2os15SystemEventTypeEPNS0_7DisplayE", (void*)OnGetVsyncEvent, nullptr },
};
template<typename... T> static u64 CallVi(int index, T... args) { return ((u64 (*)(T...))g_ViLinks[index].Original)(args...); }

static std::atomic<NnDisplay*> g_Display;
static std::atomic<NnLayer*>   g_Layer;
static std::atomic<bool>       g_IsNewLayer;
static std::atomic<u32>        g_UsedInterval; // that the layer has now, like g_LayerInterval

static u64 AddLayer(NnLayer** out, NnDisplay* display, u64 result)
{
    if ((u32)result == 0)
    {
        g_Display = display;
        g_Layer = *out;
        g_LayerInterval = g_UsedInterval = 0;
        g_IsNewLayer = true;
    }
    return result;
}
static u64 OnCreateLayer(NnLayer** out, NnDisplay* display) { return AddLayer(out, display, CallVi(Vi_CreateLayer, out, display)); }
static u64 OnCreateSizedLayer(NnLayer** out, NnDisplay* display, int width, int height) { return AddLayer(out, display, CallVi(Vi_CreateSizedLayer, out, display, width, height)); }
static u64 OnCreateLayerWithSettings(NnLayer** out, NnDisplay* display, const void* settings) { return AddLayer(out, display, CallVi(Vi_CreateLayerWithSettings, out, display, settings)); }

// false if the game's layer has to wait for it. there are others, for recordings
static bool KeepLayerInterval(NnLayer* layer, u32 interval)
{
    if (layer != g_Layer)
        return true;
    g_LayerInterval = interval;
    if (g_PacesFrames)
        return false;
    g_UsedInterval = interval;
    return true;
}
static u64 OnSetLayerInterval(NnLayer* layer, int interval, int rate)
{
    return KeepLayerInterval(layer, (u32)interval << 16 | (u32)rate) ? CallVi(Vi_SetLayerInterval, layer, interval, rate) : 0;
}
static u64 OnClearLayerInterval(NnLayer* layer) { return KeepLayerInterval(layer, 0) ? CallVi(Vi_ClearLayerInterval, layer) : 0; }
static u64 OnSet120Hz(NnDisplay* display, bool on)
{
    g_Wants120Hz = on;
    return CallVi(Vi_Set120Hz, display, on || g_AsksScreen);
}
static u64 OnSetVrr(NnDisplay* display, bool on)
{
    g_WantsVrr = on;
    return CallVi(Vi_SetVrr, display, on || g_AsksScreen);
}

// a game that didn't ask for more than 60 hz may go by this number, or not know that 0 means vrr
static u64 OnGetRefreshRate(int* rate, const NnDisplay* display)
{
    const u64 result = CallVi(Vi_GetRefreshRate, rate, display);
    if ((u32)result == 0 && g_AsksScreen && !g_WantsVrr)
        *rate = g_Wants120Hz || g_IsFast ? 120 : 60;
    return result;
}
static u64 OnGetVariableRefreshRate(int* rate, bool* is_variable, const NnDisplay* display)
{
    const u64 result = CallVi(Vi_GetVariableRefreshRate, rate, is_variable, display);
    if ((u32)result != 0 || !g_AsksScreen)
        return result;
    if (!g_Wants120Hz)
        *rate = g_IsFast ? 120 : 60;
    if (!g_WantsVrr)
        *is_variable = false;
    return result;
}

static bool g_HasAsked;

// for each picture, but it only tells the display about changes
static void UpdateScreen()
{
    NnDisplay* const display = g_Display;
    NnLayer* const layer = g_Layer;
    const bool asks = g_AsksScreen, is_new = g_IsNewLayer.exchange(false);
    const bool can_ask = display != nullptr && g_ViLinks[Vi_Set120Hz].Original != nullptr && g_ViLinks[Vi_SetVrr].Original != nullptr;
    __atomic_store_n(&g_Link.Status.NeedsOverlay120Hz, asks && !can_ask, __ATOMIC_RELAXED);
    if (can_ask && (asks != g_HasAsked || (is_new && asks)))
    {
        g_HasAsked = asks;
        CallVi(Vi_Set120Hz, display, asks || g_Wants120Hz);
        CallVi(Vi_SetVrr, display, asks || g_WantsVrr);
    }
    // without one, the screen goes by nvn's interval, but shows at most 60 pictures per second
    const u32 interval = !g_PacesFrames ? g_LayerInterval.load() : g_HasShortPictures ? 1 << 16 | 120 : 0;
    if (layer == nullptr || g_ViLinks[Vi_SetLayerInterval].Original == nullptr || g_ViLinks[Vi_ClearLayerInterval].Original == nullptr || g_UsedInterval.exchange(interval) == interval)
        return;
    if (interval != 0)
        CallVi(Vi_SetLayerInterval, layer, (int)(interval >> 16), (int)(interval & 0xFFFF));
    else
        CallVi(Vi_ClearLayerInterval, layer);
}

// ---- the signal for each picture of the screen

// some games count it, and would be twice as fast with 120 hz
static void OnWaitEvent(NnEvent* event);
static bool OnTryWaitEvent(NnEvent* event);
static bool OnTimedWaitEvent(NnEvent* event, s64 ns);
static void OnDestroyEvent(NnEvent* event);
static Link g_EventLinks[] =
{
    { "_ZN2nn2os15WaitSystemEventEPNS0_15SystemEventTypeE", (void*)OnWaitEvent, nullptr },
    { "_ZN2nn2os18TryWaitSystemEventEPNS0_15SystemEventTypeE", (void*)OnTryWaitEvent, nullptr },
    { "_ZN2nn2os20TimedWaitSystemEventEPNS0_15SystemEventTypeENS_8TimeSpanE", (void*)OnTimedWaitEvent, nullptr },
    { "_ZN2nn2os18DestroySystemEventEPNS0_15SystemEventTypeE", (void*)OnDestroyEvent, nullptr },
};

static std::atomic<NnEvent*> g_VsyncEvent;
static std::atomic<u64>      g_NextVsync;

static u64 OnGetVsyncEvent(NnEvent* event, NnDisplay* display)
{
    const u64 result = CallVi(Vi_GetVsyncEvent, event, display);
    if ((u32)result == 0)
        g_VsyncEvent = event;
    return result;
}

// the game doesn't get this one, and waits for the next. with vrr, the time between two of them changes, so this keeps a beat of
// 60 per second instead of a shortest time
static bool IsExtraVsync(const NnEvent* event)
{
    if (event != g_VsyncEvent || !g_AsksScreen || g_IsFast || g_Wants120Hz)
        return false;
    const u64 now = armGetSystemTick(), period = armGetSystemTickFreq() / ScreenRate, next = g_NextVsync;
    if (now + period / 8 < next)
        return true;
    g_NextVsync = std::max(next, now - period / 2) + period;
    return false;
}

static void OnWaitEvent(NnEvent* event)
{
    do
        ((decltype(&OnWaitEvent))g_EventLinks[0].Original)(event);
    while (IsExtraVsync(event));
}

static bool OnTryWaitEvent(NnEvent* event) { return ((decltype(&OnTryWaitEvent))g_EventLinks[1].Original)(event) && !IsExtraVsync(event); }

static bool OnTimedWaitEvent(NnEvent* event, s64 ns)
{
    const u64 start = armGetSystemTick();
    s64 left = ns;
    while (((decltype(&OnTimedWaitEvent))g_EventLinks[2].Original)(event, left))
    {
        if (!IsExtraVsync(event))
            return true;
        left = std::max<s64>(ns - (s64)armTicksToNs(armGetSystemTick() - start), 0);
    }
    return false;
}

static void OnDestroyEvent(NnEvent* event)
{
    // another one can have the same address later
    if (event == g_VsyncEvent)
        g_VsyncEvent = nullptr;
    ((decltype(&OnDestroyEvent))g_EventLinks[3].Original)(event);
}

// ----

static std::atomic<u64> g_RanAt; // the end of the last frame, or of the last wait in it

// the game can't make another frame before this returns
static void WaitWhilePaused(s64 length)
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
            SetClocks(PausedSpeed, length);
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

struct Frame
{
    int Interval; // for this picture
    s64 Length;
};

static Frame StartFrame(int interval, bool has_intervals = true)
{
    const s64 speed = GetSpeed();
    // before the wait. or at first, the clocks would go on at the last speed for all of a slow frame
    SetClocks(speed);
    const bool is_on_tv = IsOnTv(), is_without_nvn = !g_HasNvn;
    __atomic_store_n(&g_Link.Status.IsOnTv, is_on_tv, __ATOMIC_RELAXED);
    __atomic_store_n(&g_Link.Status.IsWithoutNvn, is_without_nvn, __ATOMIC_RELAXED);
    const FrameRate rate = LimitFrameRate((FrameRate)Get(g_Link.Command.FrameRate), is_on_tv || is_without_nvn);
    const s64 length = GetLength(rate, interval);
    const Frame frame = { PaceFrame(rate, interval, length, speed, has_intervals), length };
    UpdateScreen();
    return frame;
}

static void EndFrame(const Frame& frame)
{
    __atomic_add_fetch(&g_Link.Status.FrameCount, 1, __ATOMIC_RELAXED);
    WaitWhilePaused(frame.Length);
    g_RanAt = armGetSystemTick();
}

template<PresentFunction Function> static u64 OnPresent(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h)
{
    NvnWindow* window = (NvnWindow*)b;
    g_HasNvn = true; // the real one calls the sdk's function, which isn't a frame of its own then
    const int interval = g_Nvn.WindowGetPresentInterval(window);
    const Frame frame = StartFrame(interval);
    // only for this picture. what the game wants can change, and it can ask for it
    if (frame.Interval != interval)
        g_Nvn.WindowSetPresentInterval(window, frame.Interval);
    const u64 result = g_Nvn.Presents[Function](a, b, c, d, e, f, g, h);
    if (frame.Interval != interval)
        g_Nvn.WindowSetPresentInterval(window, interval);
    EndFrame(frame);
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

// ---- games that draw with vulkan or opengl, or with an nvn that this doesn't know about

static Present g_PresentBuffer; // the sdk's
static std::atomic<u64> g_Window, g_StartedAt;

// how many pictures of the screen the next one stays there. nothing can ask the sdk for it, so this remembers it
static int OnSetWindowInterval(u64 window, int interval);
static Link g_SetWindowInterval;
static std::atomic<int>  g_WindowInterval = 1;

static int OnSetWindowInterval(u64 window, int interval)
{
    g_WindowInterval = interval;
    return ((decltype(&OnSetWindowInterval))g_SetWindowInterval.Original)(window, interval);
}

// the sdk shows a picture in one window through another one, and a game can have two. only one of them is paced, or each would
// get half of the frames. the others never wait. if it stops for a second, another one takes over
static bool IsPaced(u64 window)
{
    const u64 now = armGetSystemTick();
    u64 paced = g_Window;
    if (paced != window && (now - std::max(g_StartedAt.load(), g_RanAt.load()) < armGetSystemTickFreq() || !g_Window.compare_exchange_strong(paced, window)))
        return false;
    g_StartedAt = now;
    return true;
}

static u64 OnPresentBuffer(u64 window, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h)
{
    if (g_HasNvn || !IsPaced(window))
        return g_PresentBuffer(window, b, c, d, e, f, g, h);
    const bool has_intervals = g_SetWindowInterval.Original != nullptr;
    const int interval = g_WindowInterval;
    Frame frame = StartFrame(interval, has_intervals);
    // for more than 60 fps, but no game asked for that here
    if (interval != 0)
        frame.Interval = std::max(frame.Interval, 1);
    const bool changes = has_intervals && frame.Interval != interval;
    if (changes)
        OnSetWindowInterval(window, frame.Interval);
    const u64 result = g_PresentBuffer(window, b, c, d, e, f, g, h);
    if (changes)
        OnSetWindowInterval(window, interval); // the next frame starts from this again
    EndFrame(frame);
    return result;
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
    g_GetOperationMode = (int (*)())Links_Find("_ZN2nn2oe16GetOperationModeEv");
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
    if (const char* name = Links_FindName("SetNativeWindowNextSwapInterval"))
    {
        g_SetWindowInterval = { name, (void*)OnSetWindowInterval, nullptr };
        Links_Replace(&g_SetWindowInterval, 1, true);
    }
    g_PresentBuffer = (Present)ReplacePresentBuffer((void*)OnPresentBuffer);
    g_SetExtendedSwapInterval = (decltype(g_SetExtendedSwapInterval))Links_Find("_ZN2nn2vi6detail13InternalLayer27SetNextExtendedSwapIntervalEii");
    Links_Replace(&g_SwapInterval, 1, true);
    for (Link& link : g_ViLinks)
        link.Original = Links_Find(link.Name);
    Links_Replace(g_ViLinks, Vi_Count, false);
    Links_Replace(g_EventLinks, std::size(g_EventLinks), false);
}
