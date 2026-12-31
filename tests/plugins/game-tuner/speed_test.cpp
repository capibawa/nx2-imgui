// shows the frames of a fake game to the module, which the plugin talks to like on the console

#include "../../../plugins/game-tuner/module/main.cpp"
#include "../../check.h"
#include "../../../plugins/game-tuner/modules.h"
#include "../../../plugins/game-tuner/patches.h"
#include "../../../plugins/game-tuner/speed.h"
#include "nx2-imgui/overlay.h"
#include <functional>
#include <kaihen.h>
#include <map>
#include <string>
#include <utility>
#include <vector>

static constexpr u64 Picture = 16666667; // of the screen
static u64 g_Ns = 10000000000;
static std::function<void()> g_OnSleep;
alignas(0x1000) static u64 g_OtherData[0x200];

u64 armGetSystemTick() { return g_Ns; }
u64 armGetSystemTickFreq() { return 1000000000; }
u64 armTicksToNs(u64 tick) { return tick; }
u64 armNsToTicks(u64 ns) { return ns; }
void svcSleepThread(s64 ns)
{
    g_Ns += ns;
    if (g_OnSleep)
        g_OnSleep();
}

// ---- the game's memory

static bool g_HasAccess = true, g_HasModule = true, g_CanWrite = true;
static int  g_Opened, g_Queries;
static FrameCounter g_OtherCounter;

Result svcCloseHandle(Handle) { g_Opened--; return 0; }
Result svcGetInfo(u64* out, u32 id, Handle, u64) { *out = id == InfoType_ProgramId ? 0x0100000000010123 : 0; return 0; }
void serviceClose(Service*) {}
Result kaihenOpenProcessMemoryService(Service*) { return 0; }
Result kaihenGetApplicationProcess(Service*, u64, Handle* out)
{
    g_Opened += g_HasAccess;
    *out = 1;
    return g_HasAccess ? 0 : 1;
}
Result kaihenQueryApplicationMemory(Service*, Handle, u64 address, MemoryInfo* out)
{
    g_Queries++;
    const u64 start = (u64)&g_Link;
    if (address < start)
        *out = { address, start - address, 0, 0, 0 };
    else if (address < start + 0x1000)
        *out = { start, 0x1000, g_HasModule ? (u32)MemType_CodeMutable : 0, 0, Perm_R };
    else
        return 1;
    return 0;
}
Result kaihenReadApplicationMemory(Service*, Handle, u64 address, void* out, size_t size)
{
    if (!g_HasModule)
        return 1;
    static u8 memory[0x1000];
    memcpy(memory, &g_Link, sizeof(g_Link));
    memcpy(memory + 0x200, &g_OtherCounter, sizeof(g_OtherCounter));
    const u64 offset = address - (u64)&g_Link;
    if (offset + size > sizeof(memory))
        return 1;
    memcpy(out, memory + offset, size);
    return 0;
}
Result kaihenWriteApplicationMemory(Service*, Handle, u64 address, const void* data, size_t size)
{
    if (!g_HasModule || !g_CanWrite)
        return 1;
    memcpy((void*)address, data, size);
    return 0;
}

// from inside of the game. where the data of another module is
Result svcQueryMemory(MemoryInfo* out, u32*, u64 address)
{
    const u64 start = (u64)g_OtherData, end = start + sizeof(g_OtherData);
    if (address < start)
        *out = { 0, start, 0, 0, 0 };
    else if (address < end)
        *out = { start, sizeof(g_OtherData), MemType_CodeMutable, 0, Perm_Rw };
    else
        *out = { end, -end, 0x10, 0, 0 };
    return 0;
}

// ---- the rest of the plugin

const ModuleFile SpeedModule = {};
static bool g_IsOn, g_CanSetOn = true;
static u64  g_AskedProgram;
bool Modules_IsOn(u64 program_id) { g_AskedProgram = program_id; return g_IsOn; }
bool Modules_SetOn(u64 program_id, bool is_on, const ModuleFile&)
{
    g_AskedProgram = program_id;
    if (g_CanSetOn)
        g_IsOn = is_on;
    return g_CanSetOn;
}
static int g_Logs;
void Overlay_Log(const char*, ...) { g_Logs++; }
static OverlayStatus g_Status = { .Handheld = true };
const OverlayStatus& Overlay_GetStatus() { return g_Status; }

static FrameRate g_PatchedRate;
void Patches_Reset() { g_PatchedRate = FrameRate_Own; }
void Patches_FindGame(Game&) {}
void Patches_UseSdCard() {}
bool Patches_Apply(Game&, FrameRate rate) { g_PatchedRate = rate; return true; }
PatchState Patches_GetState() { return PatchState_None; }

// ---- the game's nvn and the sdk

// with the full names, or a wrong one in the module wouldn't be noticed
static std::map<std::string, void*> g_Links;
static void*& g_SwapLink      = g_Links["_ZN2nn2vi6detail13InternalLayer34SetNextSwapIntervalForNativeWindowEi"];
static void*& g_BootstrapLink = g_Links["nvnBootstrapLoader"];
static void*& g_PresentLink   = g_Links["_ZN2nn2gs3sdk25PresentNativeWindowBufferEPvjRKNS0_16NativeSyncHandleE"];
static void*& g_IntervalLink  = g_Links["_ZN2nn2gs3sdk31SetNativeWindowNextSwapIntervalEPvi"];
static void*& g_TickLink      = g_Links["_ZN2nn2os13GetSystemTickEv"];
static void*& g_SteadyLink    = g_Links["_ZNSt3__16chrono12steady_clock3nowEv"];
static void*& g_WaitLink      = g_Links["_ZN2nn2os15WaitSystemEventEPNS0_15SystemEventTypeE"];
static void*& g_TryWaitLink   = g_Links["_ZN2nn2os18TryWaitSystemEventEPNS0_15SystemEventTypeE"];
static void*& g_TimedWaitLink = g_Links["_ZN2nn2os20TimedWaitSystemEventEPNS0_15SystemEventTypeENS_8TimeSpanE"];
static void*& g_DestroyLink   = g_Links["_ZN2nn2os18DestroySystemEventEPNS0_15SystemEventTypeE"];
static void*& g_TryPopLink    = g_Links["_ZN2nn2oe25TryPopNotificationMessageEPj"];
static void*& g_PopLink       = g_Links["_ZN2nn2oe22PopNotificationMessageEv"];
static void*& g_EventLink     = g_Links["_ZN2nn2oe27GetNotificationMessageEventEv"];

static int g_Interval;
static u64 g_Args[8];

// ---- the screen

static bool g_IsOnTv, g_HasVi; // only the sdk of switch 2 games has functions for it
static bool g_Has120Hz;        // because the game or the overlay asked
static u64  g_ShownAt;
static std::pair<int, int> g_LayerFraction; // how long each picture stays, like 1/120. nothing if the game didn't say
static std::pair<int, int> g_Asked;         // the same for games of the first switch

static int g_NextInterval;

static double GetPictureTime()
{
    std::pair<int, int> time = { std::max(g_NextInterval, 1), 60 }; // 0 only means that the game doesn't wait
    if (g_HasVi && g_LayerFraction.first != 0)
        time = g_LayerFraction; // nvn's interval doesn't matter then
    else if (!g_HasVi)
    {
        ((u64 (*)(void*, int))g_SwapLink)(nullptr, g_NextInterval);
        time = { std::max(g_Asked.first, 1), g_Asked.second };
    }
    const bool has_120_hz = !g_IsOnTv && (g_Has120Hz || g_Link.Status.NeedsOverlay120Hz);
    return std::max(60.0 * time.first / time.second, has_120_hz ? 0.5 : 1.0) * Picture;
}

// the sdk shows the pictures of a window through another one behind it, with the same functions
static constexpr u64 Window = 0x1000, OtherWindow = 0x2000, Behind = 1;
static int g_Shown;
static std::vector<int> g_Intervals; // of each picture that was shown
static std::function<void()> g_OnShow; // once

static u64 SetSdkInterval(u64 window, int interval)
{
    if ((window & Behind) == 0)
        return ((u64 (*)(u64, int))g_IntervalLink)(window | Behind, interval);
    g_NextInterval = interval;
    return 0;
}
static u64 PresentSdkBuffer(u64 window, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h)
{
    if ((window & Behind) == 0)
        return ((Present)g_PresentLink)(window | Behind, b, c, d, e, f, g, h) + 1;
    g_Shown++;
    g_Intervals.push_back(g_NextInterval);
    if (const auto on_show = std::exchange(g_OnShow, nullptr))
        on_show();
    // as if the game was always done in time
    g_ShownAt = std::max(g_Ns, g_ShownAt + (u64)GetPictureTime());
    g_Ns = g_ShownAt;
    return 5;
}

static int GetInterval(const NvnWindow*) { return g_Interval; }
static void SetInterval(NvnWindow*, int interval) { g_Interval = interval; }
static u64 GetTimestamp(const NvnDevice*) { return g_Ns; }
static u64 GetCounterTimestamp(const NvnDevice*, const void* counter) { return *(const u64*)counter; }
static u64 ShowPicture(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h)
{
    const u64 args[] = { a, b, c, d, e, f, g, h };
    memcpy(g_Args, args, sizeof(args));
    ((u64 (*)(u64, int))g_IntervalLink)(Window, g_Interval);
    ((Present)g_PresentLink)(Window, b, c, d, e, f, g, h);
    return 77;
}
static bool g_HasIntervals = true;
static void* GetProcAddress(const NvnDevice*, const char* name)
{
    const std::pair<const char*, void*> functions[] =
    {
        { "nvnQueuePresentTexture", (void*)ShowPicture }, { "nvnQueuePresentTextureSync", (void*)ShowPicture }, { "nvnQueueFlush", (void*)GetProcAddress },
        { "nvnDeviceGetTimestampInNanoseconds", (void*)GetCounterTimestamp }, { "nvnDeviceGetCurrentTimestampInNanoseconds", (void*)GetTimestamp },
        { "nvnWindowGetPresentInterval", g_HasIntervals ? (void*)GetInterval : nullptr }, { "nvnWindowSetPresentInterval", g_HasIntervals ? (void*)SetInterval : nullptr },
    };
    for (const auto& [known, function] : functions)
        if (strcmp(name, known) == 0)
            return function;
    return nullptr;
}
static void* Bootstrap(const char* name) { return strcmp(name, "nvnDeviceGetProcAddress") == 0 ? (void*)GetProcAddress : GetProcAddress(nullptr, name); }
static s64 GetSdkTick() { return g_Ns; }
static s64 GetSdkSteady() { return g_Ns + 5; }

// the messages from the console that the game hasn't read yet
static std::vector<u32> g_Messages;
static bool TryPopSdkMessage(u32* message)
{
    if (g_Messages.empty())
        return false;
    *message = g_Messages.front();
    g_Messages.erase(g_Messages.begin());
    return true;
}
// the screen gives a signal for each of its pictures
static u64 g_VsyncTime = Picture, g_NextSignal;
static bool TimedWaitSdkEvent(NnEvent*, s64 ns)
{
    const u64 signal = std::max(g_NextSignal, g_Ns);
    if (signal > g_Ns + (u64)ns)
    {
        g_Ns += ns;
        return false;
    }
    g_Ns = signal;
    g_NextSignal = signal + g_VsyncTime;
    return true;
}
static void WaitSdkEvent(NnEvent* event) { TimedWaitSdkEvent(event, INT64_MAX / 2); }
static bool TryWaitSdkEvent(NnEvent* event) { return TimedWaitSdkEvent(event, 0); }
static void DestroySdkEvent(NnEvent*) {}

static void* GetSdkEvent() { return &g_Messages; }
static u32 PopSdkMessage() { u32 message = 0; TryPopSdkMessage(&message); return message; }

static bool g_HasExtended = true;
static u64 SetSwapInterval(void*, int interval) { g_Asked = { interval, 60 }; return 0; }
static u64 SetExtendedSwapInterval(void*, int interval, int rate) { g_Asked = { interval, rate }; return 0; }

// what the display of a switch 2 game was told
static std::vector<std::string> g_Vi;
static u64 CreateSdkLayer(NnLayer** out, NnDisplay*) { *out = (NnLayer*)9; return 0; }
static u64 SetSdkLayerInterval(NnLayer* layer, int interval, int rate) 
{
    g_LayerFraction = { interval, rate };
    g_Vi.push_back("layer " + std::to_string((u64)layer) + ": " + std::to_string(interval) + "/" + std::to_string(rate));
    return 0;
}
static u64 ClearSdkLayerInterval(NnLayer* layer) { g_LayerFraction = {}; g_Vi.push_back("layer " + std::to_string((u64)layer) + ": own"); return 0; }
static u64 SetSdk120Hz(NnDisplay* display, bool on) { g_Has120Hz = on; g_Vi.push_back("120 hz " + std::to_string((u64)display) + (on ? ": on" : ": off")); return 0; }
static u64 SetSdkVrr(NnDisplay* display, bool on) { g_Vi.push_back("vrr " + std::to_string((u64)display) + (on ? ": on" : ": off")); return 0; }
static u64 GetSdkRefreshRate(int* rate, const NnDisplay*) { *rate = 0; return 0; } // for vrr
static u64 GetSdkVariableRefreshRate(int* rate, bool* is_variable, const NnDisplay*) { *rate = 120; *is_variable = true; return 0; }
static u64 GetSdkVsyncEvent(NnEvent*, NnDisplay*) { return 0; }
static void* FindVi(const char* name)
{
    return strstr(name, "RefreshRateEPbPKN") != nullptr ? (void*)GetSdkVariableRefreshRate : strstr(name, "RefreshRateEPKN") != nullptr ? (void*)GetSdkRefreshRate :
        strstr(name, "GetDisplayVsyncEvent") != nullptr ? (void*)GetSdkVsyncEvent :
        strstr(name, "CreateLayerEPPNS0_5LayerEPNS0_7DisplayE") != nullptr && strstr(name, "Eii") == nullptr ? (void*)CreateSdkLayer :
        strstr(name, "SetLayerExtendedSwapInterval") != nullptr ? (void*)SetSdkLayerInterval : strstr(name, "ClearLayerExtendedSwapInterval") != nullptr ? (void*)ClearSdkLayerInterval :
        strstr(name, "SetDisplay120Hz") != nullptr ? (void*)SetSdk120Hz : strstr(name, "SetDisplayVrr") != nullptr ? (void*)SetSdkVrr : nullptr;
}

static bool  g_HasSteady = true;

static int  g_Focus = 1; // in front
static bool g_HasFocus = true;
static int GetSdkFocus() { return g_Focus; }
static int GetSdkMode() { return g_IsOnTv; }

const char* Links_FindName(const char* part)
{
    for (const auto& [name, function] : g_Links)
        if (function != nullptr && name.find(part) != name.npos)
            return name.c_str();
    return nullptr;
}
void* Links_Find(const char* name)
{
    if (strcmp(name, "_ZN2nn2oe20GetCurrentFocusStateEv") == 0)
        return g_HasFocus ? (void*)GetSdkFocus : nullptr;
    if (strstr(name, "GetOperationMode") != nullptr)
        return (void*)GetSdkMode;
    if (strstr(name, "SetNextExtendedSwapInterval") != nullptr)
        return g_HasExtended ? (void*)SetExtendedSwapInterval : nullptr;
    if (strstr(name, "_ZN2nn2vi") != nullptr)
        return g_HasVi ? FindVi(name) : nullptr;
    return g_HasSteady && strstr(name, "steady_clock") != nullptr ? (void*)GetSdkSteady : nullptr;
}
static void* g_Locked; // a function whose links can't change
void Links_Replace(Link* links, int count, bool)
{
    for (Link* link = links; link < links + count; link++)
    {
        const auto slot = g_Links.find(link->Name);
        if (slot == g_Links.end() || slot->second == nullptr || slot->second == g_Locked)
            continue;
        link->Original = slot->second;
        slot->second = link->Replacement;
    }
}

static Present g_Present, g_PresentSync;
static u64 (*g_GetTimestamp)(const NvnDevice*);
static u64 (*g_GetCounterTimestamp)(const NvnDevice*, const void*);
static u64 g_Pid;

template<typename T> static T AskFor(const char* name)
{
    const auto bootstrap = (void* (*)(const char*))g_BootstrapLink;
    return (T)((void* (*)(const NvnDevice*, const char*))bootstrap("nvnDeviceGetProcAddress"))(nullptr, name);
}

static void ResetClock(Clock& clock)
{
    clock.~Clock();
    new (&clock) Clock();
}

// a new game with the module in it, up to its first frame
static void StartGame(int interval = 1)
{
    ResetClock(g_Tick);
    ResetClock(g_Steady);
    g_Link.Command = { .Percent = SpeedNormal };
    g_Link.Status = {};
    g_Nvn = {};
    g_BootstrapLink = (void*)Bootstrap;
    g_SwapLink = (void*)SetSwapInterval;
    g_PresentLink = (void*)PresentSdkBuffer;
    g_IntervalLink = (void*)SetSdkInterval;
    g_HasNvn = false;
    g_Window = g_StartedAt = g_RanAt = 0;
    g_SetWindowInterval = {};
    g_WindowInterval = 1;
    g_TickLink = (void*)GetSdkTick;
    g_SteadyLink = (void*)GetSdkSteady;
    g_TryPopLink = (void*)TryPopSdkMessage;
    g_PopLink = (void*)PopSdkMessage;
    g_EventLink = (void*)GetSdkEvent;
    g_WaitLink = (void*)WaitSdkEvent;
    g_TryWaitLink = (void*)TryWaitSdkEvent;
    g_TimedWaitLink = (void*)TimedWaitSdkEvent;
    g_DestroyLink = (void*)DestroySdkEvent;
    g_VsyncEvent = nullptr;
    g_HasMessageEvent = false;
    g_KeptCount = g_TakenCount = 0;
    g_Messages.clear();
    g_IsClosing = false;
    g_Display = nullptr;
    g_Layer = nullptr;
    g_Wants120Hz = g_WantsVrr = g_HasAsked = false;
    g_PacesFrames = g_IsFast = g_HasShortPictures = g_AsksScreen = false;
    g_LayerInterval = 0;
    g_Interval = interval;
    g_LayerFraction = {};
    g_Has120Hz = false;
    g_Shown = 0;
    g_IsOn = true;
    g_OnSleep = nullptr;
    g_Pid++;
    SpeedInit();
    g_Present = AskFor<Present>("nvnQueuePresentTexture");
    g_PresentSync = AskFor<Present>("nvnQueuePresentTextureSync");
    g_GetTimestamp = AskFor<decltype(g_GetTimestamp)>("nvnDeviceGetCurrentTimestampInNanoseconds");
    g_GetCounterTimestamp = AskFor<decltype(g_GetCounterTimestamp)>("nvnDeviceGetTimestampInNanoseconds");
}

static s64 GameTime() { return ((s64 (*)())g_TickLink)(); }
static s64 GameSteady() { return ((s64 (*)())g_SteadyLink)(); }

static void Show(int frames)
{
    g_Intervals.clear();
    while (frames-- > 0)
    {
        GameTime();
        GameSteady();
        g_Present(1, 2, 3, 4, 5, 6, 7, 8);
    }
}

static Speed& Update()
{
    g_Ns += 3000000000; // so that it asks the game again
    return Speed_Update(g_Pid);
}

static void Set(u32 percent, bool is_paused = false, bool keeps_frame_rate = false)
{
    Speed& speed = Speed_Update(g_Pid);
    speed.Command.Percent = percent;
    speed.Command.IsPaused = is_paused;
    speed.Command.KeepsFrameRate = keeps_frame_rate;
    Speed_Send();
    Speed_Update(g_Pid);
}

static bool IsNear(double value, double wanted) { return value > wanted * 0.98 && value < wanted * 1.02; }

struct Rates
{
    double Frames, Time, Steady, Nvn; // next to the real time. 1 is 60 frames per second
};

static Rates Measure(int frames = 240)
{
    Show(4);
    const u64 real = g_Ns, nvn = g_GetTimestamp(nullptr);
    const s64 time = GameTime(), steady = GameSteady();
    Show(frames);
    const double passed = g_Ns - real;
    return { frames * Picture / passed, (GameTime() - time) / passed, (GameSteady() - steady) / passed, (g_GetTimestamp(nullptr) - nvn) / passed };
}

static bool HasRates(double frames, double time)
{
    const Rates rates = Measure();
    return IsNear(rates.Frames, frames) && IsNear(rates.Time, time) && IsNear(rates.Steady, time) && IsNear(rates.Nvn, time);
}

// ----

static void TestSpeeds()
{
    StartGame();
    Check(GameTime() == (s64)g_Ns && GameSteady() == (s64)g_Ns + 5, "the game gets the real time at first");
    Show(3);
    Check(Update().State == SpeedState_Ready && Update().Status.FrameCount == 3, "the plugin finds the module, which sees the frames");
    Check(HasRates(1, 1) && g_Intervals.back() == 1, "nothing changes at the normal speed");
    const u64 args[] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    Check(memcmp(g_Args, args, sizeof(args)) == 0 && g_Present(1, 2, 3, 4, 5, 6, 7, 8) == 77 && g_PresentSync(1, 2, 3, 4, 5, 6, 7, 8) == 77, "nvn gets each call as it is, and the game what it returns");

    Set(50);
    Check(HasRates(0.5, 0.5) && g_Interval == 1, "at 50%, there are half as many frames and the clocks are half as fast. the game's own interval stays");
    Set(75);
    Check(HasRates(0.75, 0.75), "75% is right on average");
    Set(10);
    Check(HasRates(0.1, 0.1), "10% waits longer than nvn can");
    Set(200);
    Check(HasRates(2, 2) && g_Intervals.back() == 0 && Update().Status.NeedsOverlay120Hz, "at 200%, the game doesn't wait for the screen, which needs 120 hz for that");
    Set(400);
    Check(HasRates(2, 4), "400% is the fastest, but no screen has more than 120 pictures");
    g_IsOnTv = true;
    Check(HasRates(1, 4) && !Update().Status.NeedsOverlay120Hz && Update().Status.IsOnTv, "a tv only has 60");
    g_IsOnTv = false;
    Set(50, false, true);
    Check(HasRates(1, 0.5), "the frame rate can stay as it is");

    StartGame(2);
    Set(50);
    Show(4);
    Set(50);
    Check(HasRates(0.25, 0.5) && g_Intervals.back() == 4 && g_Interval == 2, "a game with 30 fps gets 15");
}

static void SetFrameRate(FrameRate rate)
{
    Speed_Update(g_Pid).FrameRate = rate;
    Speed_Send();
    Speed_Update(g_Pid);
}

static void TestFrameRate()
{
    StartGame(2);
    Show(3);
    Update();
    SetFrameRate(FrameRate_60);
    Check(HasRates(1, 1) && g_Intervals.back() == 1 && g_Interval == 2, "a game with 30 fps can get 60 at its normal speed, and still sees its own interval");
    Set(50);
    Check(HasRates(0.5, 0.5), "a slower speed starts from the chosen frame rate");
    Set(50, false, true);
    Check(HasRates(1, 0.5), "or keeps it");
    Set(200);
    Check(HasRates(2, 2) && g_Intervals.back() == 0, "a faster one too");
    Set(SpeedNormal, true);
    g_OnSleep = []
    {
        Speed_Update(g_Pid).Command.StepId++;
        Speed_Send();
        Speed_Update(g_Pid);
    };
    const s64 start = GameTime();
    Show(5);
    g_OnSleep = nullptr;
    Check(IsNear(GameTime() - start, 5 * (double)Picture), "a single frame is as long as the others");
    Set(SpeedNormal);

    SetFrameRate(FrameRate_40);
    Check(HasRates(2 / 3.0, 1) && *std::max_element(g_Intervals.begin(), g_Intervals.end()) == 0 && g_Interval == 2 && g_PatchedRate == FrameRate_40, "40 fps doesn't wait for the screen, or its frames would have different lengths");
    u64 shortest = Picture * 10, longest = 0;
    for (int i = 0; i < 20; i++)
    {
        const u64 before = g_Ns;
        Show(1);
        shortest = std::min(shortest, g_Ns - before);
        longest = std::max(longest, g_Ns - before);
    }
    Check(longest - shortest < 1000, "each one is as long as the others");
    Set(50);
    Check(HasRates(1 / 3.0, 0.5), "at half speed, that's 20");
    Set(SpeedNormal, true);
    g_OnSleep = []
    {
        Speed_Update(g_Pid).Command.StepId++;
        Speed_Send();
        Speed_Update(g_Pid);
    };
    const s64 paused = GameTime();
    Show(4);
    g_OnSleep = nullptr;
    Check(IsNear(GameTime() - paused, 6 * (double)Picture), "and a single frame is as long as one of 40");
    Set(SpeedNormal);
    g_IsOnTv = true;
    g_Status.Handheld = false;
    Update();
    Check(HasRates(0.5, 1) && g_Intervals.back() == 2 && g_PatchedRate == FrameRate_Own, "on a tv, it's the game's own instead, also for the patch");
    g_IsOnTv = false;
    g_Status.Handheld = true;
    Show(1); // the plugin asks the game too

    SetFrameRate(FrameRate_120);
    Check(HasRates(2, 1) && g_Intervals.back() == 0 && g_Interval == 2, "120 fps doesn't wait for the screen, but isn't faster than that");
    Check(g_PatchedRate == FrameRate_120, "it uses the patch for that");
    Set(50);
    Check(HasRates(1, 0.5), "at half speed, that's 60");
    Set(50, false, true);
    Check(HasRates(2, 0.5), "unless it keeps the frame rate");
    Set(SpeedNormal);
    g_IsOnTv = true;
    g_Status.Handheld = false;
    Update();
    Check(HasRates(1, 1) && g_PatchedRate == FrameRate_60, "on a tv, that's 60, also for the patch");
    SetFrameRate(FrameRate_30);
    Check(g_PatchedRate == FrameRate_30, "but not a lower one");
    g_IsOnTv = false;
    g_Status.Handheld = true;
    Show(1);
    SetFrameRate(FrameRate_120);
    Check(g_PatchedRate == FrameRate_120, "in handheld, it's the chosen one again");
    g_IsOnTv = true;
    Show(1);
    Update();
    Check(g_PatchedRate == FrameRate_60 && HasRates(1, 1), "if the console tells the game that it's on a tv in handheld, the patch is for the same frame rate as the module's");
    g_Status.Handheld = false;
    g_IsOnTv = false;
    Show(1);
    Update();
    Check(g_PatchedRate == FrameRate_60 && HasRates(1, 1), "also if only the console says that");
    g_Status.Handheld = true;
    Update();
    const u64 pid = g_Pid;
    Speed_Update(0); // as if the plugin was started again
    Speed_Update(pid);
    Check(g_Link.Command.FrameRate == FrameRate_120 && g_PatchedRate == FrameRate_120 && Speed_Update(pid).FrameRate == FrameRate_120, "a restart of the plugin doesn't change it");
    SetFrameRate(FrameRate_Own);
    Check(HasRates(0.5, 1) && g_Intervals.back() == 2, "the game can have its own again");

    StartGame(1);
    Show(3);
    Update();
    SetFrameRate(FrameRate_30);
    Check(HasRates(0.5, 1), "a game with 60 fps can get 30");
    Check(Speed_SetOn(false) && Speed_Update(g_Pid).State == SpeedState_Ready && g_Link.Command.FrameRate == FrameRate_Own, "turning it off brings back the game's own");
    StartGame(2);
    Show(3);
    Update();
    SetFrameRate(FrameRate_60);
    Speed_Stop();
    Check(g_Link.Command.FrameRate == FrameRate_Own, "and so does the end of the plugin");
}

// what the console's code for games of the first switch asks the screen for
static void TestOldGames()
{
    const auto ask = [](int interval)
    {
        Show(1);
        g_Asked = {};
        ((u64 (*)(void*, int))g_SwapLink)(nullptr, interval);
        return g_Asked;
    };
    using Asked = std::pair<int, int>;
    StartGame();
    Show(3);
    Update();
    Check(ask(1) == Asked(1, 60) && ask(0) == Asked(0, 60), "nothing changes for the screen");
    SetFrameRate(FrameRate_60);
    Check(ask(0) == Asked(0, 60), "also at 60 fps");
    SetFrameRate(FrameRate_120);
    Check(ask(0) == Asked(1, 120) && ask(1) == Asked(1, 60), "above that, it can show 120 pictures");
    Set(50);
    Check(ask(0) == Asked(0, 60), "but not if it's slower");
    Set(SpeedNormal);
    SetFrameRate(FrameRate_40);
    Check(ask(0) == Asked(1, 120), "40 needs that too");
    SetFrameRate(FrameRate_Own);
    Set(200);
    Check(ask(0) == Asked(1, 120), "and so does a faster game");
    g_IsOnTv = true;
    Check(ask(0) == Asked(0, 60), "a tv can't");
    g_IsOnTv = false;
    g_HasExtended = false;
    StartGame();
    Show(3);
    Update();
    SetFrameRate(FrameRate_120);
    Check(ask(0) == Asked(0, 60), "without the function for that, it stays as it is");
    g_HasExtended = true;
}

static void TestScreen()
{
    using List = std::vector<std::string>;
    const auto choose = [](FrameRate rate)
    {
        g_Vi.clear();
        SetFrameRate(rate);
        Show(3);
        return std::exchange(g_Vi, {});
    };
    NnDisplay* const display = (NnDisplay*)7;
    NnLayer* layer;
    g_HasVi = true;
    StartGame(2);
    OnCreateLayer(&layer, display);
    g_Vi.clear();
    Show(3);
    Check(g_Vi.empty(), "the display isn't told anything at first");
    Check(choose(FrameRate_30).empty(), "or for fewer frames");
    Check(choose(FrameRate_60) == List{ "120 hz 7: on", "vrr 7: on" }, "for more, the game asks for 120 hz and vrr");
    Check(choose(FrameRate_120) == List{ "layer 9: 1/120" }, "above 60, each picture can be shorter too");
    Check(choose(FrameRate_120).empty(), "it only asks once");
    Check(choose(FrameRate_40).empty(), "40 needs the same");
    Check(choose(FrameRate_Own) == List{ "120 hz 7: off", "vrr 7: off", "layer 9: own" }, "and then everything is as before");

    OnSetVrr(display, true);
    OnSetLayerInterval(layer, 1, 60);
    choose(FrameRate_120);
    OnSetLayerInterval(layer, 2, 60);
    OnSetVrr(display, false);
    OnSetVrr(display, true);
    Check(g_Vi == List{ "vrr 7: on", "vrr 7: on" }, "the game can't change that now");
    Check(choose(FrameRate_Own) == List{ "120 hz 7: off", "vrr 7: on", "layer 9: 2/60" }, "but it gets the last things that it wanted");

    choose(FrameRate_120);
    g_Vi.clear();
    g_IsOnTv = true;
    Show(3);
    Check(g_Vi == List{ "120 hz 7: off", "vrr 7: on", "layer 9: own" } && HasRates(1, 1) && g_Intervals.back() == 1, "on a tv, it has 60 fps, and nothing asks for more");
    g_Vi.clear();
    g_IsOnTv = false;
    Show(3);
    Check(g_Vi == List{ "120 hz 7: on", "vrr 7: on", "layer 9: 1/120" } && HasRates(2, 1), "in handheld, it's as before");
    OnCreateLayer(&layer, display);
    g_Vi.clear();
    Show(2);
    Check(g_Vi == List{ "120 hz 7: on", "vrr 7: on", "layer 9: 1/120" }, "a new layer gets the same");
    g_Vi.clear();
    Speed_Stop();
    Show(2);
    Check(g_Vi == List{ "120 hz 7: off", "vrr 7: on", "layer 9: own" }, "the end of the plugin takes it back");
    g_HasVi = false;

    StartGame();
    Show(3);
    Update();
    Check(choose(FrameRate_120).empty() && Update().Status.NeedsOverlay120Hz, "the plugin knows if the game can't ask");
}

static void TestLayerIntervals()
{
    NnDisplay* const display = (NnDisplay*)7;
    NnLayer* layer;
    const auto start = [&](int nvn_interval, int interval, int rate)
    {
        StartGame(nvn_interval);
        OnCreateLayer(&layer, display);
        OnSet120Hz(display, rate == 120);
        OnSetLayerInterval(layer, interval, rate);
        Show(3);
        Update();
    };
    const auto has_rates = [](FrameRate rate, u32 percent, double frames)
    {
        SetFrameRate(rate);
        Set(percent);
        return HasRates(frames, percent / 100.0);
    };
    g_HasVi = true;
    start(4, 4, 120);
    Check(has_rates(FrameRate_Own, 100, 0.5) && has_rates(FrameRate_Own, 50, 0.25) && has_rates(FrameRate_Own, 75, 0.375), "a game with an interval of 4/120 has 30 fps, and fewer if it's slower");
    Check(has_rates(FrameRate_60, 100, 1) && has_rates(FrameRate_30, 100, 0.5) && has_rates(FrameRate_120, 100, 2) && has_rates(FrameRate_40, 100, 2 / 3.0), "it can get any other frame rate");
    Check(has_rates(FrameRate_120, 50, 1) && has_rates(FrameRate_120, 25, 0.5) && has_rates(FrameRate_120, 75, 1.5), "also if it's slower then");
    Check(has_rates(FrameRate_Own, 100, 0.5) && g_LayerFraction == std::pair(4, 120), "and then its own again");
    start(1, 1, 120);
    Check(has_rates(FrameRate_Own, 100, 2) && has_rates(FrameRate_Own, 50, 1) && has_rates(FrameRate_60, 100, 1) && has_rates(FrameRate_30, 100, 0.5), "one with 120 fps can get fewer");
    start(1, 1, 50);
    Check(has_rates(FrameRate_Own, 50, 50 / 120.0) && has_rates(FrameRate_30, 100, 0.5) && has_rates(FrameRate_60, 200, 2), "so can one with vrr");

    SetFrameRate(FrameRate_30);
    Set(SpeedNormal);
    Show(2);
    g_Vi.clear();
    OnSetLayerInterval((NnLayer*)5, 1, 30);
    Check(g_Vi == std::vector<std::string>{ "layer 5: 1/30" } && g_LayerInterval == (1 << 16 | 50), "a layer for something else is left alone");

    SetFrameRate(FrameRate_60);
    Show(2);
    g_Vi.clear();
    g_IsOnTv = true;
    OnCreateLayer(&layer, display);
    Show(2);
    Check(g_Vi == std::vector<std::string>{ "120 hz 7: off", "vrr 7: off" }, "it doesn't ask for more on a tv, also if the game makes a new layer for that");
    g_IsOnTv = false;
    g_HasVi = false;
}

static void TestRefreshRate()
{
    NnDisplay* const display = (NnDisplay*)7;
    NnEvent* const event = (NnEvent*)3, * const other = (NnEvent*)4;
    NnLayer* layer;
    const auto get = []
    {
        int rate = -1, variable_rate = -1;
        bool is_variable = false;
        OnGetRefreshRate(&rate, nullptr);
        OnGetVariableRefreshRate(&variable_rate, &is_variable, nullptr);
        return std::to_string(rate) + ", " + std::to_string(variable_rate) + (is_variable ? " with vrr" : "");
    };
    const auto choose = [&](FrameRate rate)
    {
        SetFrameRate(rate);
        Show(1);
        return get();
    };
    // of 120 signals per second, how many get to the game
    const auto count = [&](NnEvent* waited, u64 vsync_time)
    {
        g_VsyncTime = vsync_time;
        const u64 start = g_Ns;
        int signals = 0;
        for (; g_Ns - start < 1000000000; signals++)
            ((void (*)(NnEvent*))g_WaitLink)(waited);
        return signals;
    };
    const auto is_near = [](int value, int wanted) { return abs(value - wanted) <= 2; }; // one at each end
    g_HasVi = true;
    StartGame();
    OnCreateLayer(&layer, display);
    OnGetVsyncEvent(event, display);
    Show(3);
    Update();
    Check(get() == "0, 120 with vrr" && is_near(count(event, Picture / 2), 120), "the game gets what the screen has");
    Check(choose(FrameRate_60) == "60, 60" && choose(FrameRate_40) == "60, 60", "unless the module asked for more than that");
    Check(is_near(count(event, Picture / 2), 60), "then it isn't told of more than 60 pictures per second");
    Check(is_near(count(event, Picture * 6 / 10), 60) && is_near(count(event, Picture * 8 / 10), 60), "also with vrr");
    Check(is_near(count(event, Picture), 60) && is_near(count(event, Picture * 2), 30), "and of all if there are fewer");
    Check(is_near(count(other, Picture / 2), 120), "other events are left alone");

    g_VsyncTime = Picture / 2;
    int tries = 0, signals = 0, timeouts = 0;
    const u64 start = g_Ns;
    for (; g_Ns - start < 1000000000; g_Ns += Picture / 20)
        signals += ((bool (*)(NnEvent*))g_TryWaitLink)(event);
    for (const u64 timed = g_Ns; g_Ns - timed < 1000000000; tries++)
        timeouts += !((bool (*)(NnEvent*, s64))g_TimedWaitLink)(event, Picture * 2);
    Check(is_near(signals, 60) && is_near(tries, 60) && timeouts == 0, "it's the same if the game only looks, or waits for some time");
    ((void (*)(NnEvent*))g_WaitLink)(event);
    const u64 before = g_Ns;
    Check(!((bool (*)(NnEvent*, s64))g_TimedWaitLink)(event, Picture * 3 / 4) && IsNear(g_Ns - before, Picture * 0.75), "which can end before the next one");

    Check(choose(FrameRate_120) == "120, 120" && is_near(count(event, Picture / 2), 120), "at 120 fps, it needs all of them");
    Set(50);
    Show(1);
    Check(get() == "60, 60" && is_near(count(event, Picture / 2), 60), "but not at half the speed");
    Set(SpeedNormal);
    OnSet120Hz(display, true);
    Check(choose(FrameRate_60) == "120, 120" && is_near(count(event, Picture / 2), 120), "a game that asked for 120 hz knows about it");
    OnSetVrr(display, true);
    Check(get() == "0, 120 with vrr", "and about vrr");
    OnSet120Hz(display, false);
    ((void (*)(NnEvent*))g_DestroyLink)(event);
    Check(is_near(count(event, Picture / 2), 120), "a new event at the same address is another one");
    g_HasVi = false;
}

// that draws with vulkan or opengl
static u64 PresentWithoutNvn(u64, u64, u64, u64, u64, u64, u64, u64) { return ((Present)g_PresentLink)(Window, 2, 3, 4, 5, 6, 7, 8); }
static void StartOtherGame(int interval)
{
    StartGame();
    g_Present = PresentWithoutNvn;
    ((u64 (*)(u64, int))g_IntervalLink)(Window, interval); // some only set it once
    Show(3);
    Update();
}

static void TestOtherGraphics()
{
    StartOtherGame(1);
    const Speed& speed = Update();
    Check(speed.CanChange() && speed.Status.FrameCount == 3 && speed.Status.IsWithoutNvn && g_Present(1, 2, 3, 4, 5, 6, 7, 8) == 6, "each picture of a game without nvn counts once");
    Check(HasRates(1, 1), "nothing changes at the normal speed");
    Set(50);
    Check(HasRates(0.5, 0.5) && g_NextInterval == 1, "it can be slower");
    Set(75);
    Check(HasRates(0.75, 0.75), "also by a part of a picture");
    Set(10);
    Check(HasRates(0.1, 0.1), "or a lot");
    Set(200);
    Check(HasRates(1, 2) && *std::min_element(g_Intervals.begin(), g_Intervals.end()) == 1 && !Update().Status.NeedsOverlay120Hz, "a faster one has no more than 60 fps");
    Set(SpeedNormal);
    SetFrameRate(FrameRate_30);
    Check(HasRates(0.5, 1), "it can get 30 fps");
    SetFrameRate(FrameRate_120);
    Check(HasRates(1, 1) && g_PatchedRate == FrameRate_60 && !Update().Status.NeedsOverlay120Hz, "but at most 60, also for its patch");
    SetFrameRate(FrameRate_40);
    Check(HasRates(1, 1) && g_PatchedRate == FrameRate_Own, "and not 40");

    StartOtherGame(2);
    Check(HasRates(0.5, 1), "a game with 30 fps");
    SetFrameRate(FrameRate_60);
    Check(HasRates(1, 1), "can get 60");
    SetFrameRate(FrameRate_Own);
    Check(HasRates(0.5, 1), "and then its own again, although it only set that once");
    Set(50);
    Check(HasRates(0.25, 0.5), "a slower speed starts from that");
    Set(SpeedNormal);
    SetFrameRate(FrameRate_60);
    ((u64 (*)(u64, int))g_IntervalLink)(Window, 3);
    SetFrameRate(FrameRate_Own);
    Check(HasRates(1 / 3.0, 1), "it can change that meanwhile");

    StartOtherGame(1);
    Set(SpeedNormal, true);
    int sleeps = 0, others = 0;
    g_OnSleep = [&]
    {
        others += ((Present)g_PresentLink)(OtherWindow, 2, 3, 4, 5, 6, 7, 8) == 6;
        if (++sleeps == 100)
            Set(SpeedNormal);
    };
    const u32 count = g_Link.Status.FrameCount;
    Show(1);
    g_OnSleep = nullptr;
    Check(sleeps == 100 && others == 100 && g_Link.Status.FrameCount == count + 1, "it can be paused, and a second window doesn't wait for that");
    g_Ns += 1500000000;
    ((Present)g_PresentLink)(OtherWindow, 2, 3, 4, 5, 6, 7, 8);
    const u32 count_then = g_Link.Status.FrameCount;
    Show(1);
    Check(count_then == count + 2 && g_Link.Status.FrameCount == count + 2, "that one takes over if the first one stops");

    g_Locked = (void*)SetSdkInterval;
    StartOtherGame(1);
    g_Locked = nullptr;
    Set(50);
    Check(HasRates(0.5, 0.5), "if the interval can't change, it waits by itself");
    Set(SpeedNormal);
    SetFrameRate(FrameRate_30);
    Check(HasRates(0.5, 1), "also for another frame rate");

    StartOtherGame(1);
    g_Present = AskFor<Present>("nvnQueuePresentTexture");
    Show(3);
    SetFrameRate(FrameRate_120);
    Show(1);
    Check(!Update().Status.IsWithoutNvn, "a game can show something else before it uses nvn");
    SetFrameRate(FrameRate_120);
    Check(HasRates(2, 1), "it's like any other then");
}

static void TestTime()
{
    StartGame();
    Show(3);
    s64 last = GameTime();
    bool goes_on = true;
    for (const u32 percent : { 400, 10, 100, 300, 25, 100 })
    {
        Set(percent);
        for (int i = 0; i < 20; i++)
        {
            Show(1);
            const s64 time = GameTime();
            goes_on &= time >= last && time - last < (s64)(5 * Picture * 4);
            last = time;
        }
    }
    Check(goes_on, "the time never goes back or jumps when the speed changes");

    Set(10);
    Show(2);
    const s64 before = GameTime();
    g_Ns += 5000000000;
    Check(GameTime() - before > 4000000000, "a game that waits for a time before its next frame gets there");
    Set(400);
    Show(2);
    const s64 left = GameTime();
    g_Ns += 3600000000000;
    Check(IsNear(GameTime() - left, 3600000000000.0), "an hour in the home menu is an hour for a fast game too");

    StartGame();
    g_Ns += 300ull * 24 * 3600 * 1000000000; // the clock starts with the console
    Check(GameTime() == (s64)g_Ns, "it works after 300 days too");
    Show(3);
    Set(50);
    Check(HasRates(0.5, 0.5), "also at another speed");
    const u64 done = g_Ns - Picture;
    Check(g_GetCounterTimestamp(nullptr, &done) <= g_GetTimestamp(nullptr), "the gpu isn't done after now");
}

static void TestPause()
{
    StartGame();
    Show(3);
    Update();
    Set(SpeedNormal, true);
    // the plugin goes on while the game is stuck in its present function
    int sleeps = 0;
    s64 paused_at = 0, time = 0;
    g_OnSleep = [&]
    {
        if (sleeps++ == 0)
            paused_at = GameTime();
        if (sleeps == 600)
        {
            time = GameTime() - paused_at;
            Set(SpeedNormal);
        }
    };
    const int shown = g_Shown;
    Show(1);
    Check(sleeps == 600 && g_Shown == shown + 1, "a paused game makes no more frames until it goes on");
    Check(time > 0 && time < (s64)Picture, "almost no time passes for it");
    const s64 resumed = GameTime();
    Show(1);
    Check(GameTime() - resumed < (s64)(3 * Picture), "and it doesn't have to catch up afterwards");

    const auto step = [](bool is_paused)
    {
        Speed& speed = Speed_Update(g_Pid);
        speed.Command.IsPaused = is_paused;
        speed.Command.StepId++;
        Speed_Send();
        Speed_Update(g_Pid);
    };
    Set(SpeedNormal, true);
    int frames = 0;
    g_OnSleep = [&] { step(true); };
    const s64 start = GameTime();
    Show(5);
    frames = (int)g_Intervals.size();
    const s64 passed = GameTime() - start;
    Check(frames == 5 && IsNear(passed, 5 * (double)Picture), "each step is one frame, and the game thinks that it took as long as usual");
    g_OnSleep = [&] { step(false); };
    Show(1);
    g_OnSleep = nullptr;
    sleeps = 0;
    g_OnSleep = [&] { if (++sleeps == 10) Set(SpeedNormal); };
    Set(SpeedNormal, true);
    Show(1);
    Check(sleeps == 10, "a step from before doesn't end the next pause");
}

static u32 ReadMessage()
{
    u32 message = 0;
    return ((bool (*)(u32*))g_TryPopLink)(&message) ? message : 0;
}

// the console suspends the game when the home menu opens. then the game either goes on, or it has to close in time
static void TestClosing()
{
    int sleeps = 0;
    const auto leave_and_wake = [&](std::vector<u32> messages, int at)
    {
        g_OnSleep = [&, messages, at]
        {
            if (++sleeps == at)
            {
                g_Ns += 5000000000;
                g_Messages = messages;
            }
            if (sleeps == 600)
                Set(SpeedNormal);
        };
    };
    // a game that reads its messages on another thread, like mario kart world
    StartGame();
    Show(3);
    Update();
    Set(SpeedNormal, true);
    g_OnSleep = [&]
    {
        if (++sleeps == 10)
            g_Messages = { 16, 4 };
        if (sleeps >= 10 && !g_Messages.empty())
            ((u32 (*)())g_PopLink)();
    };
    Show(1);
    Check(sleeps == 11 && HasRates(1, 1) && sleeps == 11, "a paused game goes on when it has to close");

    StartGame();
    Show(3);
    Update();
    Set(SpeedNormal, true);
    sleeps = 0;
    g_OnSleep = [&]
    {
        if (++sleeps == 10)
        {
            g_Ns += 5000000000;
            g_Messages = { 16 };
        }
        if (sleeps == 13)
            ((u32 (*)())g_PopLink)();
        if (sleeps == 600)
            Set(SpeedNormal);
    };
    Show(1);
    Check(sleeps == 600, "and stays paused if it doesn't have to");

    // one that reads one message in each frame
    StartGame();
    Show(3);
    Update();
    Set(SpeedNormal, true);
    sleeps = 0;
    leave_and_wake({ 16, 15, 4 }, 10);
    Show(1);
    std::vector<u32> got;
    for (int i = 0; i < 60; i++)
    {
        if (const u32 message = ReadMessage(); message != 0)
            got.push_back(message);
        Show(1);
    }
    Check(sleeps < 30 && got == std::vector<u32>{ 16, 15, 4 }, "also if it only looks for that between two frames, and it gets all messages");

    StartGame();
    Show(3);
    Update();
    Set(SpeedNormal, true);
    sleeps = 0;
    leave_and_wake({ 16 }, 10);
    Show(1);
    Check(sleeps == 600 && ReadMessage() == 16 && ReadMessage() == 0, "it stays paused if it doesn't have to close, and gets the message later");

    StartGame();
    Check(((void* (*)())g_EventLink)() == &g_Messages, "the game gets the event that it asks for");
    Show(3);
    Update();
    Set(SpeedNormal, true);
    sleeps = 0;
    leave_and_wake({ 16 }, 10);
    int frames = 0;
    for (; sleeps < 600; frames++)
    {
        ReadMessage();
        Show(1);
    }
    Check(frames == 7, "a game that waits for the event has to look by itself, and is paused again after a few frames");

    // the plugin can also pause it from the home menu. it's suspended in nvn then
    StartGame();
    Show(3);
    Update();
    sleeps = 0;
    leave_and_wake({}, -1);
    g_OnShow = []
    {
        Set(SpeedNormal, true);
        g_Ns += 5000000000;
        g_Messages = { 16, 4 };
    };
    Show(1);
    Check(sleeps < 30 && ReadMessage() == 16 && ReadMessage() == 4, "a game that was paused behind the home menu can close as well");
    g_OnSleep = nullptr;

    StartGame();
    Show(3);
    Update();
    Set(10);
    Check(HasRates(0.1, 0.1), "a slow game");
    g_Messages = { 4 };
    ReadMessage();
    Check(HasRates(1, 1), "closes at its normal speed");
}

// some games go on behind it
static void TestHomeMenu()
{
    StartGame();
    Show(3);
    Update();
    Set(SpeedNormal, true);
    int sleeps = 0;
    g_OnSleep = [&] { if (++sleeps == 10) g_Focus = 3; };
    Show(1);
    Check(sleeps == 10 && HasRates(1, 1) && sleeps == 10, "a paused game goes on behind the home menu if the console doesn't suspend it, so that it can close");
    g_OnSleep = [&] { if (++sleeps == 30) Set(SpeedNormal); };
    g_Focus = 1;
    Show(1);
    Check(sleeps == 30, "back in the game, it's paused again");
    g_OnSleep = nullptr;

    Set(10);
    g_Focus = 3;
    Check(HasRates(1, 1), "a slow game isn't slow there either");
    g_Focus = 2;
    Check(HasRates(0.1, 0.1), "but it is below the software keyboard");
    g_Focus = 1;

    g_HasFocus = false;
    StartGame();
    Show(3);
    Update();
    Set(50);
    Check(HasRates(0.5, 0.5), "it works without the sdk's function too");
    g_HasFocus = true;
}

static void TestOtherModules()
{
    g_OtherData[5] = FpsMagic;
    StartGame();
    Check(g_BootstrapLink == (void*)Bootstrap && g_TickLink == (void*)GetSdkTick, "with lite salt in the game, all links stay as they are");
    Check(Update().State == SpeedState_Ready && Update().Status.HasOtherCounter && !Update().CanChange(), "and the plugin knows why nothing works");
    g_OtherData[5] = 0;

    StartGame();
    g_BootstrapLink = (void*)Bootstrap; // it took the link from us, so there are no frames
    g_PresentLink = (void*)PresentSdkBuffer;
    g_Present = ShowPicture;
    Show(3);
    Update();
    SetFrameRate(FrameRate_120);
    Check(!Update().Status.HasOtherCounter && g_PatchedRate == FrameRate_Own && g_Link.Command.FrameRate == FrameRate_Own, "without frames, the game isn't patched");
    g_OtherCounter = { .Magic = FpsMagic };
    Check(!Update().Status.HasOtherCounter, "our own counter isn't a problem");
    g_OtherCounter.ResolutionOffset = 0x80;
    Check(Update().Status.HasOtherCounter, "lite salt is also found if its module started first");
    g_OtherCounter = {};
    Check(!Update().Status.HasOtherCounter && !Update().HasNoFrames, "without it, the plugin waits for a frame");
    g_Ns += 30000000000;
    Check(Update().HasNoFrames, "but not forever");
    g_Link.Status.FrameCount = 1;
    Check(!Update().HasNoFrames, "a late one is fine too");
    StartGame();
    Check(!Update().HasNoFrames, "the next game gets its own time");

    g_HasIntervals = false;
    StartGame();
    Check(g_Present == ShowPicture && AskFor<void*>("nvnMissing") == nullptr && AskFor<void*>("nvnQueueFlush") == (void*)GetProcAddress, "nothing is replaced that can't be changed");
    g_HasIntervals = true;
    g_HasSteady = false;
    StartGame();
    Show(3);
    Check(g_SteadyLink == (void*)GetSdkSteady && GameTime() > 0, "a missing clock is left alone");
    g_HasSteady = true;
}

static void TestPlugin()
{
    Speed_Update(0);
    Check(Update().State != SpeedState_NoGame && Speed_Update(0).State == SpeedState_NoGame, "no game");
    StartGame();
    g_IsOn = false;
    g_Queries = 0;
    Check(Update().State == SpeedState_NoModule && !Update().IsOn && g_Queries == 0 && g_AskedProgram == 0x0100000000010123, "a game without the module isn't searched");
    g_HasModule = false;
    Check(Speed_SetOn(true) && Update().State == SpeedState_NoModule && Update().IsOn && g_Queries > 0, "after turning it on, it's still missing until the game starts again");
    g_HasModule = true;
    StartGame();
    Check(Update().State == SpeedState_Ready && !Update().CanChange(), "then it's there, but waits for a frame");
    Show(1);
    Check(Update().CanChange(), "and then the speed can change");

    Set(50);
    g_CanSetOn = false;
    Check(!Speed_SetOn(false) && Update().IsOn && g_Link.Command.Percent == 50, "if it can't be turned off, nothing changes");
    g_CanSetOn = true;
    Check(Speed_SetOn(false) && Speed_Update(g_Pid).State == SpeedState_Ready && g_Link.Command.Percent == SpeedNormal && !Update().CanChange(), "turning it off brings back the normal speed");
    Check(Speed_SetOn(true) && Update().CanChange(), "it can be turned on again without a new start");

    Set(50, true);
    const u64 pid = g_Pid;
    Speed_Update(0); // as if the plugin was started again
    Speed_Update(pid);
    Check(Update().Command.Percent == 50 && Update().Command.IsPaused, "after a crash, the plugin knows that the game is paused");
    Speed_Stop();
    Check(g_Link.Command.Percent == SpeedNormal && !g_Link.Command.IsPaused, "when the plugin ends, the game goes on at its normal speed");
    Set(SpeedNormal, true);
    g_CanWrite = false;
    g_OnSleep = [] { g_CanWrite = true; };
    Speed_Stop();
    g_OnSleep = nullptr;
    Check(!g_Link.Command.IsPaused, "also if the game can't be reached right away");
    Set(50);
    g_Logs = 0;
    g_CanWrite = false;
    Speed_Stop();
    Check(g_Logs == 1, "the log says if that failed");
    g_CanWrite = true;
    Set(50);
    g_CanWrite = false;
    Set(SpeedNormal);
    g_OnSleep = [] { g_CanWrite = true; };
    Speed_Stop();
    g_OnSleep = nullptr;
    Check(g_Link.Command.Percent == SpeedNormal, "it also waits for a change that the game didn't get yet");

    StartGame();
    Show(1);
    Check(Update().Command.Percent == SpeedNormal, "the next game starts at its normal speed");
    g_HasModule = false;
    Check(Update().State == SpeedState_Ready, "one failed read isn't the end");
    for (int i = 0; i < 12; i++)
        Update();
    Check(Update().State == SpeedState_NoModule, "but many are");
    g_HasModule = true;
    g_Link.Version++;
    Check(Update().State == SpeedState_OldModule, "a module of another version isn't used");
    g_Link.Version--;
    g_HasAccess = false;
    g_Pid++;
    Check(Update().State == SpeedState_NoAccess && Update().ProgramId == 0, "a game that can't be reached");
    g_HasAccess = true;
    Check(g_Opened == 0, "the game is never kept open, or the console could freeze when it's closed");
}

int main()
{
    TestSpeeds();
    TestFrameRate();
    TestOldGames();
    TestScreen();
    TestLayerIntervals();
    TestRefreshRate();
    TestOtherGraphics();
    TestTime();
    TestPause();
    TestClosing();
    TestHomeMenu();
    TestOtherModules();
    TestPlugin();
    return CheckResult();
}
