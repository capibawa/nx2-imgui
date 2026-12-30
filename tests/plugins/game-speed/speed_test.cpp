// shows the frames of a fake game to the module, which the plugin talks to like on the console

#include "../../../plugins/game-speed/module/main.cpp"
#include "../../check.h"
#include "../../../plugins/game-speed/modules.h"
#include "../../../plugins/game-speed/speed.h"
#include "nx2-imgui/overlay.h"
#include <functional>
#include <kaihen.h>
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
    // what is behind it in the game isn't here
    const u64 offset = address - (u64)&g_Link;
    memset(out, 0, size);
    if (offset < sizeof(g_Link))
        memcpy(out, (const u8*)&g_Link + offset, std::min(size, sizeof(g_Link) - offset));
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

// ---- the game's nvn and the sdk

static int g_Interval, g_Shown;
static std::vector<int> g_Intervals; // of each picture that was shown
static u64 g_Args[8];
static std::function<void()> g_OnShow; // once

static int GetInterval(const NvnWindow*) { return g_Interval; }
static void SetInterval(NvnWindow*, int interval) { g_Interval = interval; }
static u64 GetTimestamp(const NvnDevice*) { return g_Ns; }
static u64 GetCounterTimestamp(const NvnDevice*, const void* counter) { return *(const u64*)counter; }
static u64 ShowPicture(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h)
{
    const u64 args[] = { a, b, c, d, e, f, g, h };
    memcpy(g_Args, args, sizeof(args));
    g_Shown++;
    g_Intervals.push_back(g_Interval);
    if (const auto on_show = std::exchange(g_OnShow, nullptr))
        on_show();
    g_Ns += g_Interval * Picture; // as if the game was always done in time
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
static void GetSdkEvent(void*) {}
static u32 PopSdkMessage() { u32 message = 0; TryPopSdkMessage(&message); return message; }

static void* g_BootstrapLink, * g_TickLink, * g_SteadyLink, * g_TryPopLink, * g_PopLink, * g_EventLink;
static bool  g_HasSteady = true;

static int  g_Focus = 1; // in front
static bool g_HasFocus = true;
static int GetSdkFocus() { return g_Focus; }

void* Links_Find(const char* name)
{
    if (strcmp(name, "_ZN2nn2oe20GetCurrentFocusStateEv") == 0)
        return g_HasFocus ? (void*)GetSdkFocus : nullptr;
    return g_HasSteady && strstr(name, "steady_clock") != nullptr ? (void*)GetSdkSteady : nullptr;
}
void Links_Replace(Link* links, int count, bool)
{
    for (Link* link = links; link < links + count; link++)
    {
        void** slot = strcmp(link->Name, "nvnBootstrapLoader") == 0 ? &g_BootstrapLink : strstr(link->Name, "steady_clock") != nullptr ? &g_SteadyLink :
            strcmp(link->Name, "_ZN2nn2oe25TryPopNotificationMessageEPj") == 0 ? &g_TryPopLink : strcmp(link->Name, "_ZN2nn2oe22PopNotificationMessageEv") == 0 ? &g_PopLink : strstr(link->Name, "GetNotificationMessageEvent") != nullptr ? &g_EventLink :
            strcmp(link->Name, "_ZN2nn2os13GetSystemTickEv") == 0 ? &g_TickLink : nullptr;
        if (slot == nullptr)
            continue;
        link->Original = *slot;
        *slot = link->Replacement;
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
    g_TickLink = (void*)GetSdkTick;
    g_SteadyLink = (void*)GetSdkSteady;
    g_TryPopLink = (void*)TryPopSdkMessage;
    g_PopLink = (void*)PopSdkMessage;
    g_EventLink = (void*)GetSdkEvent;
    g_HasMessageEvent = false;
    g_KeptCount = g_TakenCount = 0;
    g_Messages.clear();
    g_IsClosing = false;
    g_Interval = interval;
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
    Check(Update().State == SpeedState_Ready && Update().Status.FrameCount == 3 && Update().Status.HasClock, "the plugin finds the module, which sees the frames");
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
    Check(HasRates(2, 2) && g_Intervals.back() == 0, "at 200%, the game doesn't wait for the screen");
    Set(400);
    Check(HasRates(4, 4), "400% is the fastest");
    Set(50, false, true);
    Check(HasRates(1, 0.5), "the frame rate can stay as it is");

    StartGame(2);
    Set(50);
    Show(4);
    Set(50);
    Check(HasRates(0.25, 0.5) && g_Intervals.back() == 4 && g_Interval == 2, "a game with 30 fps gets 15");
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
    ((void (*)(void*))g_EventLink)(nullptr);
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
    TestTime();
    TestPause();
    TestClosing();
    TestHomeMenu();
    TestOtherModules();
    TestPlugin();
    return CheckResult();
}
