// runs the overlay on a pc, with a fake console and fake plugins

#define IMGUI_DEFINE_MATH_OPERATORS
#include "../../check.h"
#define main RunHost
#include "main.cpp"
#undef main
#include "menu.cpp"
#include "session.h"
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <set>
#include <stdarg.h>
#include "heap.h"
#include <stdio.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

// ---- fake console

static constexpr u64 HomePid = 9;
static bool g_HasRoom = true;
bool Heap_HasRoom(size_t) { return g_HasRoom; }
static constexpr Handle ControlSession = 1;
enum : u32 { Hen_CreateSession, Hen_RequestExit, Hen_Application };

struct FakePlugin
{
    std::string           Name;
    void                (*DrawMenu)() = nullptr;
    void                (*DrawHud)() = nullptr;
    u32                   Version = LinkVersion;
    bool                  HudShown = true, HudOutsideGames = false, Asks120Hz = false;
    bool                  Hangs = false, Stops = false, ClosesWithB = false, GoesBackWithB = false;
    u64                   DrawMs = 0; // how long it takes
    std::function<void(u8* memory, LinkDone* done)> Damage;
    std::string           Title, Summary, PluginVersion, Author, Repository;
    OverlayDot            Dot = OverlayDot_None; // next to the summary
    size_t                InfoSize = 0, DoneSize = 0; // of an older LinkConnect and LinkDone
    u32                   HudIntervalMs = 500;
    bool                  HasNoMarks = false; // it was built before the overlay could fade
    size_t                ImageSpace = LinkMaxMemorySize; // for each picture

    ImGuiContext*         Context = nullptr;
    Handle                Session = INVALID_HANDLE;
    bool                  IsRefused = false;
    DrawRequest           Last = {};
    int                   Requests = 0;
    float                 DeltaTime = 0;
    std::vector<u8>       Memory = std::vector<u8>(LinkMaxMemorySize);
    size_t                MemorySize = 0; // that it shares
    std::optional<LinkDone> Pending;      // until the overlay has larger memory

    bool IsKeyDown(ImGuiKey key)
    {
        ImGuiContext* before = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(Context);
        const bool down = Context != nullptr && ImGui::IsKeyDown(key);
        ImGui::SetCurrentContext(before);
        return down;
    }
};

struct FakeMessage
{
    Handle  Session;
    Result  Error;
    Message Content;
    u64     ArrivesAt;
};

static struct
{
    u64        Ns;
    InputState In;
    bool       Handheld, LightTheme, GameInFront, Locked;
    u32        Sleeps;
    bool       HasLooked, HasMissedUnlock; // for the lock screen
    u64        GamePid;
    int        FailedLooks; // the next ones for the game
    bool       Blocked;
    Result     InitResult, PresentResult, ThemeResult;
    bool       RouteBroken, BufferBusy;

    bool       ScreenOpen, Asks120Hz, Route, PreferHome, HasConsole;
    int        Inits, Presents;
    int        HiddenPresents, Refused; // since it was hidden, and what the display didn't take
    u64        PresentedAt, TakeNs;     // how long the display needs for a picture
    u64        OpenNs, PresentNs;       // how long opening the layer and drawing a picture take
    bool       KeptOld;                 // it was hidden before the display took an empty one
    bool       BlockedAtClose;
    u64        ClosedOver;              // the program behind it
    int        Index;
    u64        HiddenAt;
    std::vector<u32> Pixels, Layer, Buffers[ScreenBufferCount], Shown;
    ScreenStrip Strips[ScreenStripCount];
    std::string Log, Settings;
    std::function<bool(u64 ms)> Script; // false ends the overlay

    std::vector<std::shared_ptr<FakePlugin>> Plugins;
    std::deque<FakeMessage> Messages;
    std::set<Handle> Handles;
    Handle     LastHandle;
    std::map<Handle, FakePlugin*> Shared;
    int        Mapped;
    bool       HandleError;
    ThreadFunc ControlThread;

    std::deque<FakeMessage>   ToSend; // from programs that aren't plugins. they get their session from hen later
    std::map<Handle, Result>  Answers;
} g_Console;

static Handle NewHandle()
{
    g_Console.Handles.insert(++g_Console.LastHandle);
    return g_Console.LastHandle;
}

u64 armGetSystemTick() { return g_Console.Ns += 1000; }
u64 armTicksToNs(u64 tick) { return tick; }
void armDCacheFlush(void*, size_t) {}
void svcSleepThread(s64 ns) { g_Console.Ns += ns; }
Result svcSignalEvent(Handle) { return 0; }
Result svcCloseHandle(Handle handle)
{
    g_Console.HandleError |= g_Console.Handles.erase(handle) != 1;
    return 0;
}
Result svcCreateSession(Handle* server, Handle* client, u32, u64)
{
    *server = NewHandle();
    *client = NewHandle();
    return 0;
}
// there is no real thread. it runs whenever hen sent something, until it would wait
Result threadCreate(Thread*, ThreadFunc entry, void*, void*, size_t, int, int core)
{
    if (core != -2)
        return 1; // like before kaihen 1.0.0, so that everything is drawn here
    g_Console.ControlThread = entry;
    return 0;
}
Result svcGetThreadPriority(s32* out, Handle) { *out = 44; return 0; }
Result svcSetThreadPriority(Handle, u32) { return 0; }
Result threadStart(Thread*) { return 0; }
Result threadWaitForExit(Thread*) { return 0; }
Result threadClose(Thread*) { return 0; }
Result svcCancelSynchronization(Handle) { return 0; }
Result pluginRuntimeInitializeWithService(Handle*, Handle* control) { *control = ControlSession; return 0; }
void pluginRuntimeExit() {}
// kaihen only gives the main thread 8 KB
static size_t g_StackSize = 0x2000;
static bool   g_HasStack = true; // for imgui, whenever something was drawn
int pluginRunWithStack(int (*entry)(void* context), void* context, size_t stack_size)
{
    g_StackSize = stack_size;
    const int rc = entry(context);
    g_StackSize = 0x2000;
    return rc;
}

void Overlay_Log(const char* fmt, ...)
{
    static char line[0x4000];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    g_Console.Log += line;
    g_Console.Log += '\n';
}

void Log_SetName(const char*) {}
void Log_Exit() {}
RunningPrograms System_FindPrograms()
{
    if (g_Console.FailedLooks > 0)
        return g_Console.FailedLooks--, RunningPrograms{};
    return { g_Console.GamePid, HomePid };
}
Result System_IsHandheld(bool* out) { *out = g_Console.Handheld; return 0; }
Result System_IsLight(bool* out)
{
    if (R_SUCCEEDED(g_Console.ThemeResult))
        *out = g_Console.LightTheme;
    return g_Console.ThemeResult;
}
// the real one only notices that the console was unlocked if it was asked before
SystemFocus System_FindFocus()
{
    g_Console.HasLooked = true;
    return { g_Console.GameInFront && !g_Console.Locked, !g_Console.Locked && !g_Console.HasMissedUnlock, g_Console.Sleeps };
}
Result Input_Init() { return 0; }
void Input_Exit() {}
void Input_Block(bool block) { g_Console.Blocked = block; }
void SystemFonts_Add() {}

bool Overlay_LoadSettings(char* out, size_t size)
{
    return snprintf(out, size, "%s", g_Console.Settings.c_str()) < (int)size;
}

bool Overlay_OpenSdCard() { return true; }

bool Overlay_SaveSettings(const char* text)
{
    g_Console.Settings = text;
    return true;
}

// ---- fake updater, updater_test has the real one

static Updater     g_FakeUpdater;
static std::string g_Updates; // what was asked for

void           Updater_Open(bool) { g_Updates += "open "; }
const Updater& Updater_Update() { return g_FakeUpdater; }
void           Updater_Check() { g_Updates += "check "; }
void           Updater_Install() { g_Updates += "install "; }
void           Updater_Cancel() { g_Updates += "cancel "; }
void           Updater_Restart() { g_Updates += "restart "; }
void           Updater_Exit() { g_Updates += "exit"; }

// ---- fake plugins

static void SendControl(u32 command) { g_Console.Messages.push_back({ ControlSession, 0, { MessageType_Request, command } }); }

static FakePlugin* FindPlugin(Handle session)
{
    for (auto& plugin : g_Console.Plugins)
        if (plugin->Session == session)
            return plugin.get();
    return nullptr;
}

template <typename T>
static void Send(FakePlugin& plugin, u32 command, const T& data, Handle attached = INVALID_HANDLE, size_t size = sizeof(T))
{
    FakeMessage message = { plugin.Session, 0, { MessageType_Request, command } };
    memcpy(message.Content.Data, &data, sizeof(data));
    message.Content.Size = size;
    message.Content.Attached = attached;
    message.ArrivesAt = g_Console.Ns + (command == LinkCommand_NextRequest || command == LinkCommand_CloseMenu || command == LinkCommand_GoBack ? plugin.DrawMs * 1000000 : 0);
    g_Console.Messages.push_back(message);
}

static void SendDone(FakePlugin& plugin, LinkDone done)
{
    strncpy(done.Summary, plugin.Summary.c_str(), sizeof(done.Summary) - 1);
    done.Dot = plugin.Dot;
    done.Asks120Hz = plugin.Asks120Hz;
    // older ones don't know that, but the size of their messages is rounded up
    Send(plugin, LinkCommand_NextRequest, done, INVALID_HANDLE, plugin.Version <= LinkVersion_NoMouse ? 16 : plugin.DoneSize != 0 ? plugin.DoneSize : sizeof(done));
}

// it's over without another word
static void Crash(FakePlugin& plugin) { g_Console.Messages.push_back({ plugin.Session, KERNELRESULT(ConnectionClosed), {} }); }

static FakePlugin& AddPlugin(FakePlugin plugin)
{
    g_Console.Plugins.push_back(std::make_shared<FakePlugin>(std::move(plugin)));
    SendControl(Hen_CreateSession);
    return *g_Console.Plugins.back();
}

static Handle Share(FakePlugin& plugin, size_t size)
{
    plugin.MemorySize = size;
    const Handle handle = NewHandle();
    g_Console.Shared[handle] = &plugin;
    return handle;
}

static void Answer(FakePlugin& plugin, const DrawRequest& request)
{
    plugin.Last = request;
    plugin.Requests++;
    if (plugin.Hangs)
        return;
    if (!request.Menu && !request.Hud)
    {
        SendDone(plugin, { 0, plugin.HudShown });
        return;
    }
    ImGuiContext* before = ImGui::GetCurrentContext();
    if (plugin.Context == nullptr)
    {
        ImGui::SetCurrentContext(nullptr);
        Ui_Init();
        plugin.Context = ImGui::GetCurrentContext();
    }
    ImGui::SetCurrentContext(plugin.Context);
    if (request.Opened)
        Ui_Reopen();
    Ui_NewFrame(request.Input, request.Status);
    plugin.DeltaTime = ImGui::GetIO().DeltaTime;
    if (request.Hud)
        plugin.DrawHud();
    if (request.Hud && request.Menu && !plugin.HasNoMarks)
        Picture_EndHud();
    if (request.Menu)
        plugin.DrawMenu();
    const bool leaves = request.Menu && (plugin.ClosesWithB || plugin.GoesBackWithB) && ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false);
    Ui_Render();
    size_t size = plugin.MemorySize;
    while (size < Picture_GetSize(LinkMaxMemorySize) && plugin.Version > LinkVersion_NoMouse)
        size *= 2;
    if (request.MissingImage != 0)
        Picture_SendAgain(request.MissingImage);
    bool has_more = false;
    LinkDone done = { (u32)Picture_Write(plugin.Memory.data(), std::min(plugin.Memory.size(), Picture_GetSize(0) + plugin.ImageSpace), &has_more), plugin.HudShown };
    done.HasMoreImages = has_more;
    ImGui::SetCurrentContext(before);
    if (plugin.Damage)
        plugin.Damage(plugin.Memory.data(), &done);
    if (plugin.Stops)
        Crash(plugin);
    else if (size != plugin.MemorySize)
    {
        plugin.Pending = done;
        const Handle handle = Share(plugin, size);
        Send(plugin, LinkCommand_SetMemory, LinkMemory{ (u32)size }, handle);
    }
    else if (leaves)
    {
        plugin.Pending = done;
        Send(plugin, plugin.GoesBackWithB ? LinkCommand_GoBack : LinkCommand_CloseMenu, 0, INVALID_HANDLE, 0);
    }
    else
        SendDone(plugin, done);
}

Result Session_Receive(const Handle* sessions, int count, u64 timeout_ns, int* out_index, Message* out)
{
    for (const u64 end = g_Console.Ns + timeout_ns;;)
    {
        u64 next = end;
        for (auto message = g_Console.Messages.begin(); message != g_Console.Messages.end(); ++message)
            for (int i = 0; i < count; i++)
            {
                if (sessions[i] != message->Session)
                    continue;
                if (message->ArrivesAt > g_Console.Ns)
                {
                    next = ImMin(next, message->ArrivesAt);
                    continue;
                }
                *out_index = i;
                *out = message->Content;
                const Result rc = message->Error;
                g_Console.Messages.erase(message);
                return rc;
            }
        if (sessions[0] == ControlSession || next >= end)
            break;
        g_Console.Ns = next;
    }
    if (sessions[0] == ControlSession)
        return KERNELRESULT(Cancelled);
    g_Console.Ns += timeout_ns;
    return KERNELRESULT(TimedOut);
}

Result Session_Reply(Handle session, Result result, const void* data, size_t size, Handle attached)
{
    if (session == ControlSession)
    {
        if (attached != INVALID_HANDLE && !g_Console.ToSend.empty())
        {
            FakeMessage message = g_Console.ToSend.front();
            g_Console.ToSend.pop_front();
            message.Session = attached - 1;
            g_Console.Messages.push_back(message);
            return 0;
        }
        // hen gives the session to the next plugin that has none
        FakePlugin* plugin = attached != INVALID_HANDLE ? FindPlugin(INVALID_HANDLE) : nullptr;
        if (plugin == nullptr)
            return 0;
        plugin->Session = attached - 1;
        LinkConnect info = { plugin->Version, plugin->HudIntervalMs, plugin->DrawMenu != nullptr, plugin->DrawHud != nullptr, plugin->HudOutsideGames, {} };
        strncpy(info.Name, plugin->Name.c_str(), sizeof(info.Name) - 1);
        strncpy(info.Title, plugin->Title.c_str(), sizeof(info.Title) - 1);
        strncpy(info.PluginVersion, plugin->PluginVersion.c_str(), sizeof(info.PluginVersion));
        strncpy(info.Author, plugin->Author.c_str(), sizeof(info.Author));
        strncpy(info.Repository, plugin->Repository.c_str(), sizeof(info.Repository));
        const Handle memory = Share(*plugin, plugin->Version == LinkVersion_FixedMemory ? LinkMaxMemorySize : LinkFirstMemorySize);
        Send(*plugin, LinkCommand_Connect, info, memory, plugin->Version <= LinkVersion_NoMouse ? 60 : plugin->InfoSize != 0 ? plugin->InfoSize : sizeof(info));
        return 0;
    }
    FakePlugin* plugin = FindPlugin(session);
    if (plugin == nullptr)
        g_Console.Answers[session] = result;
    else if (R_FAILED(result))
        plugin->IsRefused = true;
    else if (size == 0)
        SendDone(*plugin, std::exchange(plugin->Pending, std::nullopt).value_or(LinkDone{ 0, plugin->HudShown }));
    else
    {
        DrawRequest request = {};
        if (plugin->Version > LinkVersion_NoMouse)
            memcpy(&request, data, sizeof(request));
        else
        {
            // what plugins built for 0.9.1 or before get
            struct
            {
                u64                 Buttons;
                HidAnalogStickState StickL, StickR;
                bool                Touching;
                float               TouchX, TouchY;
                bool                Home, Power, Capture, Chat;
                OverlayStatus       Status;
                bool                Menu, Hud, Opened;
            } old;
            Check(size == sizeof(old), "an old plugin gets what it was built for");
            memcpy(&old, data, sizeof(old));
            request = { { old.Buttons, old.StickL, old.StickR, old.Touching, old.TouchX, old.TouchY, old.Home, old.Power, old.Capture, old.Chat }, old.Status, old.Menu, old.Hud, old.Opened };
        }
        Answer(*plugin, request);
    }
    return 0;
}

void tmemLoadRemote(TransferMemory* t, Handle handle, size_t size, u32 perm) { *t = { handle, size, perm }; }
Result tmemMap(TransferMemory* t)
{
    // the console only maps all of it
    FakePlugin* plugin = g_Console.Shared[t->handle];
    if (t->size != plugin->MemorySize)
        return 1;
    t->map_addr = plugin->Memory.data();
    g_Console.Mapped++;
    return 0;
}
Result tmemUnmap(TransferMemory* t)
{
    t->map_addr = nullptr;
    g_Console.Mapped--;
    return 0;
}

void Input_LogProblems() {}
InputState Input_Read()
{
    if (g_Console.Script && !g_Console.Script(g_Console.Ns / 1000000))
    {
        g_Console.Script = nullptr;
        SendControl(Hen_RequestExit);
    }
    g_Console.HasMissedUnlock |= !g_Console.HasLooked;
    g_Console.ControlThread(nullptr);
    return g_Console.In;
}

static bool g_IsUpToDate = true; // all pictures had everything that was drawn

Result Screen_Init() { return 0; }
Result Screen_Open()
{
    g_Console.Inits++;
    g_Console.Ns += g_Console.OpenNs;
    if (R_FAILED(g_Console.InitResult))
        return g_Console.InitResult;
    g_Console.Pixels.assign(ScreenWidth * ScreenStripHeight, 0);
    g_Console.Strips[0].Pixels = g_Console.Pixels.data();
    g_Console.Layer.assign(ScreenWidth * ScreenLayerHeight, 0);
    g_Console.Strips[0].Layer = g_Console.Layer.data();
    for (auto& buffer : g_Console.Buffers)
        buffer.assign(ScreenWidth * ScreenHeight, 0);
    g_Console.Index = 0;
    g_Console.HiddenPresents = -1; // both buffers are free
    g_Console.ScreenOpen = true;
    return 0;
}
void Screen_Ask120Hz(bool ask) { g_Console.Asks120Hz = ask && g_Console.ScreenOpen; }
void Screen_Close(u64 behind_pid, u64)
{
    g_Console.Asks120Hz = false;
    g_Console.ScreenOpen = g_Console.Route = false;
    g_Console.ClosedOver = behind_pid;
    g_Console.BlockedAtClose = g_Console.Blocked;
}
bool Screen_GetBuffer(ScreenBuffer* out)
{
    *out = { g_Console.Strips, g_Console.Index };
    return !g_Console.BufferBusy && g_Console.HiddenPresents < 1 && g_Console.Ns - g_Console.PresentedAt >= g_Console.TakeNs;
}
void Screen_Copy(ScreenStrip&, int x0, int y0, int x1, int y1)
{
    for (int y = y0; y < y1; y++)
        std::copy_n(&g_Console.Pixels[y % ScreenStripHeight * ScreenWidth + x0], x1 - x0, &g_Console.Buffers[g_Console.Index][y * ScreenWidth + x0]);
}
// everything that is shown, drawn at once
static const std::vector<u32>& DrawAgain()
{
    static constexpr RasterTarget target = { ScreenWidth, ScreenHeight };
    static std::vector<u32> pixels, layer(ScreenWidth * RasterTileSize);
    static RasterContent nothing, content;
    const RasterScene scene = GetScene(g_Host);
    pixels.assign(ScreenWidth * ScreenHeight, 0);
    Raster_GetContent(target, scene, &content);
    Raster_DrawStrip(target, scene, Raster_FindChanges(target, nothing, content), pixels.data(), layer.data(), 0, ScreenHeight);
    return pixels;
}
Result Screen_Present()
{
    if (R_FAILED(g_Console.PresentResult))
        return g_Console.PresentResult;
    g_Console.Ns += g_Console.PresentNs;
    // it doesn't give a buffer back while it's hidden, and one is on screen
    if (!g_Console.Route && g_Console.HiddenPresents++ >= 1)
    {
        g_Console.Refused++;
        return 1;
    }
    g_Console.Shown = g_Console.Buffers[g_Console.Index];
    const bool is_empty = std::all_of(g_Console.Shown.begin(), g_Console.Shown.end(), [](u32 pixel) { return pixel == 0; }); // before it closes
    g_IsUpToDate &= is_empty || g_Console.Shown == DrawAgain();
    g_Console.Presents++;
    g_Console.PresentedAt = g_Console.Ns;
    g_HasStack &= g_StackSize >= 0x10000;
    g_Console.Index ^= 1;
    return 0;
}
Result Screen_Show(u64 behind_pid, u64 console_pid)
{
    g_Console.HasConsole = console_pid == HomePid;
    g_Console.PreferHome = behind_pid == HomePid;
    g_Console.Route = !g_Console.RouteBroken;
    g_Console.HiddenPresents = 0;
    return g_Console.RouteBroken;
}
void Screen_Hide()
{
    if (g_Console.Route)
        g_Console.HiddenAt = g_Console.Ns;
    g_Console.KeptOld |= g_Console.Route && g_Console.Ns - g_Console.PresentedAt < g_Console.TakeNs;
    g_Console.Route = false;
}

static constexpr u64 OpenCombo = MenuCombo;

// the menu opens or closes at about that time, c has to be held for a moment before
static bool HoldC(u64 ms, u64 at) { return ms + 300 >= at && ms < at + 100; }

static void DrawMenu()
{
    ImGui::SetNextWindowPos(ImVec2(20, 100), ImGuiCond_Once);
    ImGui::Begin("menu", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    if (ImGui::Button("Stop the plugin"))
        g_Console.Plugins[0]->Stops = true;
    ImGui::Text("%.0f seconds", ImGui::GetTime());
    ImGui::End();
    ImGui::SetNextWindowPos(ImVec2(600, 20), ImGuiCond_Once);
    ImGui::ShowDemoWindow();
}

static void DrawHud()
{
    static int count;
    ImGui::SetNextWindowPos(ImVec2(8, 8));
    ImGui::Begin("hud", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs);
    ImGui::Text("%d", count++);
    ImGui::End();
}

static void Run(std::vector<FakePlugin> plugins, std::function<bool(u64 ms)> script)
{
    g_Console = {};
    g_Console.GameInFront = true;
    g_Console.GamePid = 100;
    g_Console.LastHandle = 100;
    g_Console.Script = std::move(script);
    for (FakePlugin& plugin : plugins)
        AddPlugin(std::move(plugin));
    new (&g_Host) Host();
    g_LastPlugin.clear();
    g_Updates.clear();
    RunHost();
    if (ImGui::GetCurrentContext() != nullptr)
        ImGui::DestroyContext();
    for (auto& plugin : g_Console.Plugins)
        if (plugin->Context != nullptr)
            ImGui::DestroyContext(plugin->Context);
    if (!g_Console.Handles.empty() || g_Console.HandleError || g_Console.Mapped != 0)
        Check(false, "a handle or memory wasn't closed, or was closed twice");
}

static void RunPlugin(std::function<bool(u64 ms)> script, bool hud = false)
{
    Run({ { "test", DrawMenu, hud ? DrawHud : nullptr } }, std::move(script));
}

static FakePlugin& Plugin0() { return *g_Console.Plugins[0]; }

// ---- one plugin

static void TestGivingInputBack()
{
    bool opened = false, waits = false, released = false;
    RunPlugin([&](u64 ms)
    {
        // the left stick is stuck, or its controller lies on it
        g_Console.In.Buttons = 1ull << 18;
        g_Console.In.Buttons |= (ms > 1000 && ms < 1200) || (ms > 3000 && ms < 3500) ? (u64)OpenCombo : 0;
        if (ms > 2000 && ms < 2100)
            opened = g_Console.Blocked && g_Host.Menu.PassInput;
        if (ms > 3300 && ms < 3400)
            waits = g_Console.Blocked && g_Console.BlockedAtClose;
        if (ms > 3700)
            released = !g_Console.Blocked;
        return ms < 4000;
    });
    Check(opened && waits && released, "a stuck stick keeps the input neither from the menu, nor from the game after it. only the buttons that close it do");
    Check(g_Console.Log.find("3 buttons, held 0x40b00") != std::string::npos, "the log tells what is still held");

    RunPlugin([&](u64 ms)
    {
        g_Console.In.Buttons = ms > 1000 && ms < 1200 ? (u64)OpenCombo : 0;
        g_Console.In.Home = ms > 3000 && ms < 3100;
        return ms < 4000;
    });
    Check(!g_Console.Blocked && !g_Console.BlockedAtClose && g_Console.Inits == 1, "after home, the home menu gets the input before the layer closes, which takes a while");
}

static void TestOpenAndClose()
{
    bool untouched = true, opened = false, held_back = false, passed = false, blocked_until_release = false, released = false, clean = false;
    int idle_presents = 0;
    RunPlugin([&](u64 ms)
    {
        g_Console.In.Buttons = 0;
        if (ms < 200)
        {
            untouched &= g_Console.Inits == 0 && g_Console.Log.empty();
            return true;
        }
        if (ms < 400)
        {
            g_Console.In.Buttons = OpenCombo;
            if (ms > 300)
            {
                opened = g_Console.Route && g_Console.Blocked && !g_Console.PreferHome;
                held_back = !ImGui::IsKeyDown(ImGuiKey_GamepadL2);
                // the corner has nothing on it, so the game has to show through
                clean = g_Console.Shown[g_Console.Shown.size() - 1 - ScreenWidth] == 0 && g_Console.Shown[0] == 0;
            }
        }
        else if (ms < 600)
        {
            g_Console.In.Buttons = ms < 450 ? 0 : (u64)HidNpadButton_ZL;
            if (ms > 550)
                passed = ImGui::IsKeyDown(ImGuiKey_GamepadL2);
        }
        else if (ms < 5000)
        {
            if (ms > 2500 && idle_presents == 0)
                idle_presents = -g_Console.Presents;
        }
        else if (ms < 5300)
        {
            if (idle_presents < 0)
                idle_presents += g_Console.Presents;
            g_Console.In.Buttons = OpenCombo;
            if (ms > 5200)
                blocked_until_release = !g_Console.Route && !g_Console.ScreenOpen && g_Console.Blocked;
        }
        else if (ms > 5400)
        {
            released = !g_Console.Blocked;
            return false;
        }
        return true;
    });
    Check(untouched, "the screen and the sd card aren't used before the overlay is opened");
    Check(opened, "the combo opens the overlay and takes the input from the game");
    Check(clean, "the game shows through where nothing is drawn");
    Check(held_back, "imgui doesn't get the combo");
    Check(passed, "imgui gets the buttons after that");
    Check(idle_presents <= 6, "nothing is drawn while nothing changes");
    Check(blocked_until_release, "the game doesn't get the buttons that closed the overlay");
    Check(released, "the game gets the input back once they are released");
}

// opens the overlay, does something at one second, and returns true if it closed right away and gave the input back
static bool ClosesAfter(std::function<void()> action)
{
    bool was_open = false, closed = false;
    RunPlugin([&](u64 ms)
    {
        g_Console.In.Buttons = 0;
        g_Console.In.Chat = HoldC(ms, 500);
        if (ms < 1000)
            was_open = g_Console.Route;
        else
            action();
        if (ms > 2200)
            closed = !g_Console.ScreenOpen && !g_Console.Blocked;
        return ms <= 2200;
    });
    return was_open && closed;
}

static void TestSystem()
{
    Check(ClosesAfter([] { g_Console.In.Home = true; g_Console.In.Buttons = HidNpadButton_A; }), "home closes it and gives the input back, even with a button held");
    Check(ClosesAfter([] { g_Console.In.Power = true; }), "power closes it");
    Check(ClosesAfter([] { g_Console.Sleeps = 1; }) && g_Console.Log.find("close: sleep mode") != std::string::npos, "it closes too if the console goes to sleep by itself");
    bool stays_open = false;
    RunPlugin([&](u64 ms)
    {
        g_Console.Sleeps = 5;
        g_Console.In.Buttons = ms > 3000 && ms < 3200 ? (u64)OpenCombo : 0;
        stays_open = g_Console.Route && g_Console.Blocked;
        return ms < 6000;
    });
    Check(stays_open, "but not because it slept before the menu was opened");
    Check(ClosesAfter([] { g_Console.GamePid = 200; }), "a new game closes it");
    Check(ClosesAfter([] { g_Console.Handheld = true; }), "undocking closes it");
    Check(ClosesAfter([] { g_Console.PresentResult = 1; g_Console.In.Buttons = HidNpadButton_A; }) == false, "a held button keeps the input blocked");
    Check(ClosesAfter([] { g_Console.PresentResult = 1; g_Console.In.StickL.x = JOYSTICK_MAX; }), "a screen that stopped working closes it");

    bool hidden = false, back = false;
    RunPlugin([&](u64 ms)
    {
        g_Console.In.Buttons = ms > 100 && ms < 200 ? (u64)OpenCombo : 0;
        g_Console.In.Capture = ms > 1000 && ms < 1100;
        if (ms > 1200 && ms < 1400)
            hidden = !g_Console.Route && g_Console.Blocked;
        if (ms > 1800)
            back = g_Console.Route;
        return ms < 2000;
    });
    Check(hidden && back, "it hides for a moment for screenshots");
    Check(g_Console.Refused == 0, "and doesn't draw until it's back");

    bool blocked = false;
    RunPlugin([&](u64 ms)
    {
        g_Console.InitResult = 1;
        g_Console.In.Buttons = ms > 100 && ms < 200 ? (u64)OpenCombo : 0;
        blocked |= g_Console.Blocked;
        return ms < 1000;
    });
    Check(!blocked && g_Console.Inits == 1 && g_Console.Log.find("can't open the overlay") != std::string::npos, "without a screen, it logs why and leaves the input alone");

    RunPlugin([&](u64 ms)
    {
        g_Console.RouteBroken = true;
        g_Console.In.Buttons = ms > 100 && ms < 200 ? (u64)OpenCombo : 0;
        return ms < 1000;
    });
    Check(!g_Console.ScreenOpen && !g_Console.Blocked && g_Console.Log.find("doesn't show the layer") != std::string::npos, "it closes when the system doesn't show it");

    bool prefer_home = false;
    RunPlugin([&](u64 ms)
    {
        g_Console.GameInFront = false;
        g_Console.In.Buttons = ms > 100 && ms < 200 ? (u64)OpenCombo : 0;
        prefer_home |= g_Console.Route && g_Console.PreferHome;
        return ms < 1000;
    });
    Check(prefer_home, "over the home menu, the game stays hidden");

    // the console only knows a second after a press that the game isn't in front anymore
    const auto shows_game_after = [](std::function<bool(u64 ms)> home, u64 leaves_at, u64 open_at)
    {
        bool shows_game = false;
        RunPlugin([&](u64 ms)
        {
            g_Console.In.Home = home(ms);
            g_Console.GameInFront = ms < leaves_at;
            g_Console.In.Buttons = ms > open_at && ms < open_at + 100 ? (u64)OpenCombo : 0;
            shows_game |= g_Console.Route && !g_Console.PreferHome;
            return ms < open_at + 1500;
        });
        return shows_game;
    };
    Check(!shows_game_after([](u64 ms) { return ms > 1000 && ms < 1100; }, 2000, 1400), "right after home, the game doesn't show up behind the menu");
    Check(shows_game_after([](u64 ms) { return ms > 1000 && ms < 1800; }, 9000, 2000), "but it does after quick settings");
    Check(shows_game_after([](u64 ms) { return (ms > 1000 && ms < 1100) || (ms > 1400 && ms < 1500); }, 9000, 1800), "and after a second press that goes back to it");

    // tap down the left side of the window until the button is hit
    u64 stopped_at = 0;
    RunPlugin([&](u64 ms)
    {
        g_Console.In.Chat = HoldC(ms, 500);
        const u64 tap = ms > 1000 ? (ms - 1000) / 200 : 0;
        g_Console.In.Touching = ms > 1000 && (ms - 1000) % 200 < 100;
        g_Console.In.TouchX = 60;
        g_Console.In.TouchY = 60 + tap * 12;
        if (!Plugin0().Stops)
            stopped_at = ms;
        return ms < 5000;
    });
    Check(stopped_at < 4900 && !g_Console.ScreenOpen && !g_Console.Blocked, "the stop button ends the plugin and leaves nothing behind");
}

// ---- hud

struct HudRun
{
    bool Shown, Blocked;
};

// does something from 5 seconds on, and tells what is on screen at some point
static HudRun HudAt(u64 at, std::function<void(u64 ms)> action)
{
    HudRun result = {};
    RunPlugin([&](u64 ms)
    {
        g_Console.In = {};
        if (ms >= 5000)
            action(ms);
        result.Blocked |= g_Console.Blocked;
        result.Shown = g_Console.Route;
        return ms < at;
    }, true);
    result.Blocked |= g_Console.Blocked;
    return result;
}

static void TestHud()
{
    HudRun run = HudAt(4900, [](u64) {});
    Check(run.Shown && !run.Blocked, "the hud shows over a game, and the game keeps its input");
    Check(g_Console.HasConsole, "and the console can show the volume and notifications");
    Check(g_Console.Presents > 0 && g_Console.Presents < 8, "it only draws twice a second");
    Check(!HudAt(9000, [](u64) { g_Console.GameInFront = false; }).Shown, "it hides behind the home menu and the lock screen");
    Check(!HudAt(9000, [](u64) { g_Console.GamePid = 0; }).Shown, "it hides when the game ends");

    const auto home = [](u64 ms, u64 length) { g_Console.In.Home = ms < 5000 + length; };
    Check(!HudAt(5200, [&](u64 ms) { home(ms, 100); }).Shown, "home hides it right away");
    Check(g_Console.ClosedOver == 100, "and closes it over the game, the home menu only opens after the release");
    Check(!HudAt(9000, [](u64) { g_Console.GameInFront = false; }).Shown && g_Console.ClosedOver == HomePid, "without a press, it closes over what is in front now");
    Check(HudAt(9000, [&](u64 ms) { home(ms, 100); }).Shown, "it comes back in the game");
    Check(!HudAt(5400, [&](u64 ms) { home(ms, 800); }).Shown && HudAt(6200, [&](u64 ms) { home(ms, 800); }).Shown, "holding home opens quick settings, and it comes back above them");
    const auto close = [&](u64 ms) { home(ms, 800); g_Console.In.Home |= ms > 7000 && ms < 7100; };
    Check(!HudAt(7500, close).Shown && HudAt(11000, close).Shown, "if home closes them, it only comes back once it's known what is in front");
    Check(!HudAt(7500, [](u64 ms) { g_Console.In.Power = ms < 5100; }).Shown, "power hides it too");

    run = HudAt(11000, [](u64 ms) { g_Console.Handheld = true; });
    Check(run.Shown && g_Console.Inits == 2, "it comes back after undocking");
    run = HudAt(12000, [](u64 ms) { g_Console.PresentResult = ms < 6000; });
    Check(run.Shown, "it comes back after the screen failed");
    RunPlugin([](u64 ms) { g_Console.InitResult = ms < 8000; return ms < 15000; }, true);
    Check(g_Console.Presents > 0 && g_Console.Inits <= 4 && g_Console.Log.find("can't open the overlay") == g_Console.Log.rfind("can't open the overlay"), "it tries again without a screen, slowly, and logs it once");

    // several screenshots, the hud changes in all of them
    run = HudAt(11000, [](u64 ms) { g_Console.In.Capture = ms % 1000 < 100; });
    Check(run.Shown && g_Console.Inits == 1 && g_Console.Refused == 0, "it stays open for screenshots");

    Check(!HudAt(9000, [](u64) { Plugin0().HudShown = false; }).Shown, "the plugin can turn it off");

    FakePlugin slow = { "slow", nullptr, DrawHud };
    slow.HudIntervalMs = 60000;
    int asked = 0;
    Run({ slow }, [&](u64 ms)
    {
        if (ms < 5000)
            asked = -Plugin0().Requests;
        return ms < 10000;
    });
    asked += Plugin0().Requests;
    Check(asked >= 4 && asked <= 6, "a plugin with a slow hud is still asked each second, or it would stop too late");

    bool menu = false;
    run = HudAt(8000, [&](u64 ms)
    {
        g_Console.In.Buttons = (ms > 5100 && ms < 5300) || (ms > 6000 && ms < 6200) ? (u64)OpenCombo : 0;
        menu |= ms > 5500 && ms < 5900 && g_Console.Blocked && g_Console.Route;
    });
    Check(menu && run.Shown && !g_Console.Blocked && g_Console.Inits == 1, "the menu opens from the hud and goes back to it");
}

static bool g_HasHudText;
static void DrawHudWithText()
{
    if (g_HasHudText)
        DrawHud();
}

static void TestEmptyHud()
{
    bool empty = true, shown = false, empty_again = false, menu = false, closed = false;
    Run({ { "test", DrawMenu, DrawHudWithText } }, [&](u64 ms)
    {
        g_HasHudText = ms > 5000 && ms < 7000;
        g_Console.In.Buttons = (ms > 9000 && ms < 9100) || (ms > 10000 && ms < 10100) ? (u64)OpenCombo : 0;
        if (ms < 5000)
            empty &= !g_Console.Route;
        if (ms > 6500 && ms < 7000)
            shown = g_Console.Route;
        if (ms > 8500 && ms < 9000)
            empty_again = !g_Console.Route;
        if (ms > 9500 && ms < 10000)
            menu = g_Console.Route && g_Console.Blocked;
        closed = !g_Console.Route && !g_Console.Blocked;
        return ms < 14000;
    });
    Check(empty && Plugin0().HudShown && Plugin0().Requests > 5, "a hud without anything to show leaves the screens to the console");
    Check(shown && empty_again && g_Console.Refused == 0, "it shows once there is something, and hides again after that");
    Check(menu && closed, "the menu still opens and closes over it");

    // for a game that can't ask for a faster screen
    bool asks = false, asks_at_home = true, asks_again = false, stopped = false;
    g_HasHudText = false;
    FakePlugin asking = { "test", DrawMenu, DrawHudWithText };
    asking.Asks120Hz = true;
    Run({ asking }, [&](u64 ms)
    {
        g_Console.GameInFront = ms < 5000 || ms > 8000;
        Plugin0().Asks120Hz = ms < 11000;
        if (ms > 4500 && ms < 5000)
            asks = g_Console.Asks120Hz && !g_Console.Route;
        if (ms > 7500 && ms < 8000)
            asks_at_home = g_Console.Asks120Hz;
        if (ms > 10500 && ms < 11000)
            asks_again = g_Console.Asks120Hz;
        if (ms > 12500)
            stopped = g_Console.ScreenOpen && !g_Console.Asks120Hz;
        return ms < 13000;
    });
    Check(asks && !asks_at_home && asks_again && stopped, "an empty hud can ask for 120 hz, but only over the game and as long as it wants to");

    // it was hidden before the display took the empty picture
    shown = false;
    Run({ { "test", nullptr, DrawHudWithText } }, [&](u64 ms)
    {
        g_HasHudText = ms > 5000;
        if (ms > 4900 && ms < 5000)
            g_Console.HiddenPresents = 1;
        shown = g_Console.Route;
        return ms < 6500;
    });
    Check(shown && g_Console.Refused == 0 && g_Console.Inits == 1, "it also shows if there was no buffer left");

    // the plugin can answer at any time, and the display takes a picture a bit later
    bool kept_old = false, hidden = true;
    for (const u64 draw_ms : { 0, 15, 25, 30 })
    {
        FakePlugin slow = { "test", nullptr, DrawHudWithText };
        slow.DrawMs = draw_ms;
        Run({ slow }, [&](u64 ms)
        {
            g_Console.TakeNs = 16666667;
            g_HasHudText = ms > 4500 && ms / 700 % 2 == 0;
            return ms < 9500;
        });
        kept_old |= g_Console.KeptOld;
        hidden &= g_Console.HiddenAt != 0 && g_Console.Inits == 1;
    }
    Check(hidden && !kept_old, "and it doesn't leave its last text on screen");
}

static void TestChatButton()
{
    bool opened = false, once = true, closed = false;
    RunPlugin([&](u64 ms)
    {
        // a tap, then held twice
        g_Console.In.Chat = (ms > 500 && ms < 700) || (ms > 1000 && ms < 3000) || (ms > 4000 && ms < 4500);
        if (ms < 1200)
            once &= !g_Console.Blocked;
        if (ms > 1500 && ms < 4000)
            once &= opened = g_Console.Blocked && g_Console.Route;
        closed = !g_Console.Blocked && !g_Console.Route;
        return ms < 5000;
    });
    Check(opened && once && closed, "holding c opens and closes the menu, a tap doesn't");
}

static void TestIdle()
{
    int passes = 0;
    RunPlugin([&](u64 ms)
    {
        // closed while it waits for a buffer
        g_Console.In.Buttons = (ms >= 100 && ms < 200) || (ms >= 1000 && ms < 1100) ? OpenCombo : 0;
        g_Console.BufferBusy = ms >= 980;
        passes += ms >= 2000;
        return ms < 3000;
    });
    Check(!g_Console.ScreenOpen && passes <= 31, "it rarely wakes up while it's closed");
}

// ---- several plugins

template <int X>
static void DrawBoxHud()
{
    ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(X, 10), ImVec2(X + 20, 30), IM_COL32(X, 0, 0, 255));
}

template <int X>
static void DrawBoxMenu()
{
    ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(X, 200), ImVec2(X + 20, 220), IM_COL32(X, 0, 0, 255));
    ImGui::SetNextWindowPos(ImVec2(800, 100));
    ImGui::Begin("menu");
    ImGui::Button("button");
    ImGui::End();
}

// in imgui's 1280x720
static u32 PixelAt(int x, int y) { return g_Console.Shown[(y * ScreenHeight / 720) * ScreenWidth + x * ScreenWidth / 1280]; }
static bool IsShown(int x, int y) { return g_Console.Route && PixelAt(x + 5, y) == IM_COL32(x, 0, 0, 255); }
static bool IsHudShown(int x) { return IsShown(x, 15); }
static bool IsMenuShown(int x) { return IsShown(x, 205); }
// it's in the middle
static bool IsOwnMenuShown() { return PixelAt(640, 360) != 0; }
// where the rows of its pages start, below the title and the back button
static float GetPageTop()
{
    static constexpr float space = (Theme::RowHeight - Theme::ControlHeight) / 2;
    return ImGui::FindWindowByName("nx2-imgui")->Pos.y + Theme::WindowPadding - space + Theme::RowHeight + Theme::Detail::TitleSpace;
}

static FakePlugin First() { return { "first", DrawBoxMenu<100>, DrawBoxHud<100> }; }
static FakePlugin Second() { return { "second", DrawBoxMenu<200>, DrawBoxHud<200> }; }
static FakePlugin HudOnly() { return { "hud only", nullptr, DrawBoxHud<50> }; }

static u64 Press(u64 ms, u64 at, u64 buttons) { return ms >= at && ms < at + 100 ? buttons : 0; }

static void TestTheme()
{
    bool dark = false, light = false;
    Run({ First() }, [&](u64 ms)
    {
        // opens it, closes it, and opens it again after the theme was changed
        g_Console.In.Chat = HoldC(ms, 1000) || HoldC(ms, 2000) || HoldC(ms, 3000);
        g_Console.LightTheme = ms > 2500;
        if (ms > 1500 && ms < 1950)
            dark = IsMenuShown(100) && !Plugin0().Last.Status.LightTheme;
        light = IsMenuShown(100) && Plugin0().Last.Status.LightTheme;
        return ms < 3800;
    });
    Check(dark && light, "a plugin gets the console's theme each time the menu opens");

    bool kept_light = false;
    RunPlugin([&](u64 ms)
    {
        // without a hud, closing the menu also closes the layer
        g_Console.In.Chat = HoldC(ms, 1000) || HoldC(ms, 2000) || HoldC(ms, 3000);
        g_Console.LightTheme = true;
        g_Console.ThemeResult = ms > 2500 ? 1 : 0;
        kept_light = g_Console.Inits == 2 && Plugin0().Last.Menu && Plugin0().Last.Status.LightTheme;
        return ms < 3800;
    });
    Check(kept_light && g_Console.Log.find("can't read the console's theme") != std::string::npos,
          "when the theme can't be read after reopening the layer, it logs why and keeps the last theme");
}

// past two plugins to the right side of the footer
static u64 OpenSettings(u64 ms)
{
    return Press(ms, 1000, OpenCombo) | Press(ms, 1400, HidNpadButton_Down) | Press(ms, 1600, HidNpadButton_Down) |
           Press(ms, 1800, HidNpadButton_Right) | Press(ms, 2000, HidNpadButton_A);
}

static void TestThemeSettings()
{
    bool popup = false, cancelled = false, light = false, dark = false, returned = false;
    Run({ First(), Second() }, [&](u64 ms)
    {
        g_Console.In.Buttons = OpenSettings(ms) | Press(ms, 2400, HidNpadButton_A) | Press(ms, 2800, HidNpadButton_B) |
                               Press(ms, 3200, HidNpadButton_A) | Press(ms, 3500, HidNpadButton_Down) | Press(ms, 3800, HidNpadButton_Down) |
                               Press(ms, 4100, HidNpadButton_A) | Press(ms, 4500, HidNpadButton_A) | Press(ms, 4800, HidNpadButton_Up) |
                               Press(ms, 5100, HidNpadButton_A) | Press(ms, 5500, HidNpadButton_A) | Press(ms, 5800, HidNpadButton_Up) |
                               Press(ms, 6100, HidNpadButton_A) | Press(ms, 6500, HidNpadButton_B) | Press(ms, 6900, HidNpadButton_A);
        if (ms > 2600 && ms < 2800)
            popup = g_Page == Page_Settings && ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
        if (ms > 3000 && ms < 3200)
            cancelled = g_Page == Page_Settings && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) && g_Console.Settings.empty();
        if (ms > 4300 && ms < 4500)
            light = g_Host.Status.LightTheme && g_Console.Settings.find("theme = light") != std::string::npos;
        if (ms > 5300 && ms < 5500)
            dark = !g_Host.Status.LightTheme && g_Console.Settings.find("theme = dark") != std::string::npos;
        g_Console.LightTheme = ms > 5400;
        returned = g_Page == Page_Settings;
        return ms < 7300;
    });
    Check(popup && cancelled, "B closes the theme choices without leaving Settings or saving");
    Check(light && dark, "Light and Dark take effect immediately and the dropdown reopens at the saved theme");
    Check(g_Host.Status.LightTheme && g_Console.Settings.find("theme = system") != std::string::npos, "choosing System reads the current console theme");

    Check(returned, "B returns focus to Settings in the footer");

    bool tapped = false;
    Run({ First(), Second() }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 1000, OpenCombo) | Press(ms, 3400, HidNpadButton_B);
        const bool footer = ms >= 1500 && ms < 1600, field = ms >= 2100 && ms < 2200, option = ms >= 2700 && ms < 2800;
        g_Console.In.Touching = footer || field || option || (ms >= 3900 && ms < 4000);
        if (g_Console.In.Touching)
        {
            const ImGuiContext& g = *ImGui::GetCurrentContext();
            const ImRect area = option && !g.OpenPopupStack.empty() ? g.OpenPopupStack[0].Window->WorkRect : ImGui::FindWindowByName("nx2-imgui")->WorkRect;
            g_Console.In.TouchX = area.Max.x - 50;
            g_Console.In.TouchY = footer || option ? area.Max.y - 20 : field ? GetPageTop() + Theme::Settings::Height / 2 : area.Min.y + 90;
        }
        if (ms > 3100 && ms < 3400)
            tapped = g_Page == Page_Settings && g_Host.Status.LightTheme;
        return ms < 4400;
    });
    Check(tapped && Plugin0().Last.Menu && Plugin0().Last.Status.LightTheme, "a theme chosen by touch also applies to a plugin opened from the list");

    Run({ First() }, [&](u64 ms)
    {
        g_Console.In.Chat = HoldC(ms, 1000);
        g_Console.Settings = "theme = dark\ncheck_for_updates = 0\n";
        g_Console.LightTheme = true;
        g_Console.ThemeResult = 1;
        return ms < 1700;
    });
    Check(Plugin0().Last.Menu && !Plugin0().Last.Status.LightTheme && g_Console.Log.find("can't read the console's theme") == std::string::npos,
          "the single plugin shortcut uses the saved override without querying the console");
}

static void TestHoldSetting()
{
    // opens Settings and chooses the second plugin there
    bool direct = false, closed = false, list = false;
    Run({ First(), Second() }, [&](u64 ms)
    {
        g_Console.In.Buttons = OpenSettings(ms) | Press(ms, 2300, HidNpadButton_Down) | Press(ms, 2600, HidNpadButton_A) | Press(ms, 2900, HidNpadButton_Down) |
                               Press(ms, 3200, HidNpadButton_Down) | Press(ms, 3500, HidNpadButton_A) | Press(ms, 4000, OpenCombo) | Press(ms, 8000, OpenCombo);
        g_Console.In.Chat = (ms > 5000 && ms < 5500) || (ms > 6500 && ms < 7000);
        if (ms > 6000 && ms < 6500)
            direct = IsMenuShown(200) && !IsMenuShown(100) && g_Console.Blocked;
        if (ms > 7500 && ms < 8000)
            closed = !IsMenuShown(200) && !g_Console.Blocked;
        if (ms > 8500)
            list = IsOwnMenuShown() && !IsMenuShown(200) && g_Console.Blocked;
        return ms < 8800;
    });
    Check(g_Console.Settings.find("hold_c = second\n") != std::string::npos, "the plugin for holding c can be chosen in Settings");
    Check(direct && closed, "holding c opens its menu without the list, and closes it");
    Check(list, "the combo still opens the list");

    const auto hold = [](std::vector<FakePlugin> plugins, const char* settings)
    {
        bool is_list = false;
        Run(std::move(plugins), [&](u64 ms)
        {
            g_Console.Settings = settings;
            g_Console.In.Chat = ms > 1000 && ms < 1500;
            if (ms > 2000)
                is_list = IsOwnMenuShown() && g_Host.MenuPlugin == nullptr && g_Console.Blocked;
            return ms < 2300;
        });
        return is_list;
    };
    Check(hold({ First(), Second() }, ""), "without the setting, holding c opens the list");
    Check(hold({ First(), Second() }, "hold_c = gone\n") && g_Console.Log.find("gone isn't connected") != std::string::npos,
          "if the chosen plugin isn't running, it opens the list and logs why");
    Check(hold({ First() }, "hold_c = gone\n"), "even if there is only one other plugin");
    FakePlugin newer = First();
    newer.Version = LinkVersion + 1;
    Check(hold({ newer, Second() }, "hold_c = first\n"), "or if the chosen one needs a newer version");

    // a row with a hint is higher
    const auto get_height = [](std::vector<FakePlugin> plugins)
    {
        float height = 0;
        Run(std::move(plugins), [&](u64 ms)
        {
            g_Console.In.Buttons = OpenSettings(ms);
            if (ms > 2300 && g_Page == Page_Settings)
                height = ImGui::FindWindowByName("nx2-imgui")->Size.y;
            return ms < 2500;
        });
        return height;
    };
    const float two = get_height({ First(), Second() }), only = get_height({ First() });
    Check(two > 0 && only == two + Theme::RowHeight - Theme::Settings::Height, "with only one menu, Settings says what the two shortcuts open");
}

// the combo always opens the list, or a controller without c would have no way to what is only there
static void TestFirstMenu()
{
    struct Opened
    {
        bool IsList, IsMenu; // the first plugin's
        bool operator==(const Opened&) const = default;
    };
    static constexpr Opened list = { true, false }, menu = { false, true };
    const auto open = [](std::vector<FakePlugin> plugins, bool with_c)
    {
        Opened opened = {};
        Run(std::move(plugins), [&](u64 ms)
        {
            g_Console.In.Buttons = with_c ? 0 : Press(ms, 1000, OpenCombo);
            g_Console.In.Chat = with_c && HoldC(ms, 1000);
            opened = { g_Console.Route && g_Console.Blocked && IsOwnMenuShown() && g_Host.MenuPlugin == nullptr, g_Console.Blocked && IsMenuShown(100) };
            return ms < 1600;
        });
        return opened;
    };
    FakePlugin first = First(), second = Second();
    // or their boxes would be there without a menu too
    first.DrawHud = second.DrawHud = nullptr;
    Check(open({ first }, false) == list && open({ first, HudOnly() }, false) == list, "the combo opens the list, also if there is only one menu");
    Check(open({ first }, true) == menu && open({ first, HudOnly() }, true) == menu, "holding c opens the only menu, and plugins without one don't count");
    Check(open({ first, second }, false) == list && open({ first, second, HudOnly() }, false) == list && open({ first, second }, true) == list && open({ first, second, HudOnly() }, true) == list,
        "with two, both open the list");
    Check(open({}, false) == list && open({}, true) == list && open({ HudOnly() }, false) == list && open({ HudOnly() }, true) == list, "and without any too");

    // past the only plugin to the footer
    bool updates = false, details = false, log = false, plugin = false, back = false, closed = false;
    first.GoesBackWithB = true;
    g_FakeUpdater = { .Version = "1.0.0", .Size = 1000 };
    Run({ first }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 1000, OpenCombo) | Press(ms, 1300, HidNpadButton_Down) | Press(ms, 1500, HidNpadButton_A) | Press(ms, 1800, HidNpadButton_X) |
                               Press(ms, 2100, HidNpadButton_B) | Press(ms, 2400, HidNpadButton_B) | Press(ms, 2700, HidNpadButton_Right) | Press(ms, 2900, HidNpadButton_A) |
                               Press(ms, 3200, HidNpadButton_Down) | Press(ms, 3400, HidNpadButton_Down) | Press(ms, 3600, HidNpadButton_A) | Press(ms, 3900, HidNpadButton_B) |
                               Press(ms, 4200, HidNpadButton_B) | Press(ms, 4500, HidNpadButton_Up) | Press(ms, 4700, HidNpadButton_A) | Press(ms, 5200, HidNpadButton_B) |
                               Press(ms, 5700, HidNpadButton_B);
        if (ms > 1700 && ms < 1800)
            details = g_Page == Page_Details && g_DetailsOf == "first";
        if (ms > 2000 && ms < 2100)
            log = g_Page == Page_Log && g_Log.Title == "first";
        if (ms > 3800 && ms < 3900)
            updates = g_Page == Page_Updates && g_Updates == "open check ";
        if (ms > 5000 && ms < 5200)
            plugin = IsMenuShown(100);
        if (ms > 5500 && ms < 5700)
            back = IsOwnMenuShown() && !IsMenuShown(100) && g_Console.Blocked;
        closed = !g_Console.Blocked && !g_Console.ScreenOpen;
        return ms < 6100;
    });
    Check(details && log && updates, "with only one plugin, a controller without c gets to its details and log, the settings and updates");
    Check(plugin && back && closed, "and to its menu, and b goes back to the list and then closes it");

    // it never asks to go back
    first.GoesBackWithB = false;
    bool stays = false, reopened = false;
    closed = false;
    Run({ first }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 1500, HidNpadButton_B) | Press(ms, 2000, OpenCombo) | Press(ms, 2500, OpenCombo);
        g_Console.In.Chat = HoldC(ms, 1000);
        if (ms > 1800 && ms < 2000)
            stays = IsMenuShown(100);
        if (ms > 2300 && ms < 2500)
            closed = !g_Console.Blocked && !g_Console.ScreenOpen;
        reopened = g_Console.Route && IsOwnMenuShown() && !IsMenuShown(100) && g_Console.Blocked;
        return ms < 2900;
    });
    Check(stays && closed && reopened, "a plugin that does nothing with b can't keep the list away");

    // zr is also the button of the mouse, which is over the plugin
    bool early = false, blocked = true;
    Run({ first }, [&](u64 ms)
    {
        const bool opens = ms >= 1000 && ms < 2000, closes = ms >= 3000 && ms < 4000;
        g_Console.In.Buttons = opens || closes ? (u64)OpenCombo : 0;
        g_Console.In.Mouse = MouseSide_Right;
        g_Console.In.MouseX = 640;
        g_Console.In.MouseY = 360;
        early |= Plugin0().Last.Menu || g_Page != Page_List;
        if (ms > 1100 && ms < 3900)
            blocked &= g_Console.Blocked;
        closed = !g_Console.Blocked && !g_Console.ScreenOpen;
        return ms < 4300;
    });
    Check(!early && blocked && closed, "holding the combo chooses nothing in the list, and the game gets nothing of it");
}

static void TestSeveralPlugins()
{
    bool huds = false, list = false, quiet = false, menu = false, no_leak = true, back = false;
    Run({ First(), Second(), HudOnly() }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 6000, HidNpadButton_Down) | Press(ms, 7000, HidNpadButton_A) | Press(ms, 9000, OpenCombo);
        FakePlugin &first = *g_Console.Plugins[0], &second = *g_Console.Plugins[1];
        if (ms > 4000 && ms < 4900)
            huds = IsHudShown(50) && IsHudShown(100) && IsHudShown(200) && !g_Console.Blocked;
        if (ms > 5500 && ms < 5900)
        {
            list = g_Console.Route && g_Console.Blocked && !IsMenuShown(100) && !IsMenuShown(200) && IsOwnMenuShown();
            quiet = !first.Last.Menu && !second.Last.Menu && first.Last.Input.Buttons == 0;
        }
        if (ms > 7000 && ms < 7100)
            no_leak &= !second.IsKeyDown(ImGuiKey_GamepadFaceRight);
        if (ms > 8000 && ms < 8900)
            menu = !IsMenuShown(100) && IsMenuShown(200) && IsHudShown(50) && IsHudShown(100) && IsHudShown(200) && !first.Last.Menu;
        if (ms > 9500)
            back = IsHudShown(50) && IsHudShown(100) && IsHudShown(200) && !IsMenuShown(200) && !g_Console.Blocked;
        return ms < 10000;
    });
    Check(huds, "all huds are on screen together");
    Check(list && quiet, "the combo opens a list, and the plugins don't get its input");
    Check(menu, "it opens the menu of the chosen plugin, above the huds");
    Check(no_leak, "that plugin doesn't get the button that chose it");
    Check(back, "the combo closes the menu, and the huds stay");

    // the huds are slow, so nothing else draws a new picture
    FakePlugin first = First(), second = Second();
    bool closed = false;
    Run({ first, second }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 6000, OpenCombo);
        for (auto& plugin : g_Console.Plugins)
            plugin->Hangs = ms > 5500;
        if (ms > 6100)
            closed = !IsOwnMenuShown();
        return ms < 6250;
    });
    Check(closed, "the list disappears right away");

    bool empty = false;
    Run({ HudOnly() }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo);
        empty = g_Console.Route && g_Console.Blocked && IsOwnMenuShown();
        return ms < 5500;
    });
    Check(empty, "without any menu, the list says so");
}

static void TestClosingPlugin()
{
    FakePlugin first = First();
    first.ClosesWithB = true;
    bool open = false, closed = true, stays = true, held = true, released = false, again = false;
    Run({ first }, [&](u64 ms)
    {
        g_Console.In.Buttons = ms >= 6000 && ms < 6500 ? (u64)HidNpadButton_B : 0;
        g_Console.In.Chat = HoldC(ms, 5000) || HoldC(ms, 7000);
        if (ms > 5500 && ms < 6000)
            open = IsMenuShown(100) && g_Console.Blocked;
        if (ms > 6100 && ms < 7000)
            closed &= !IsMenuShown(100) && !IsOwnMenuShown();
        if (ms > 5500)
            stays &= IsHudShown(100);
        if (ms > 6100 && ms < 6500)
            held &= g_Console.Blocked;
        if (ms > 6600 && ms < 6950)
            released = !g_Console.Blocked;
        again = IsMenuShown(100) && g_Console.Blocked;
        return ms < 7500;
    });
    Check(open && closed && stays, "a plugin can close its menu, and its hud stays");
    Check(held && released, "the game doesn't get the button that did it");
    Check(again, "the menu can be opened again");

    Run({ first, Second() }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 6000, HidNpadButton_A) | Press(ms, 7000, HidNpadButton_B);
        if (ms > 6500 && ms < 7000)
            open = IsMenuShown(100);
        if (ms > 7300)
            closed = !IsMenuShown(100) && !IsOwnMenuShown() && !g_Console.Blocked;
        return ms < 7500;
    });
    Check(open && closed, "that closes the list too, if it was opened from there");

    Run({ first }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 6000, HidNpadButton_B) | Press(ms, 6300, OpenCombo);
        g_Console.In.Chat = HoldC(ms, 5000) || HoldC(ms, 6700);
        // it answers after the menu was closed and opened again
        Plugin0().DrawMs = ms >= 6000 && ms < 6100 ? 800 : 0;
        if (ms > 6400 && ms < 6500)
            closed = !IsMenuShown(100);
        again = IsMenuShown(100) && g_Console.Blocked;
        return ms < 7500;
    });
    Check(closed && again, "if it's too late, it doesn't close the menu that was opened since");
}

static void TestGoingBack()
{
    FakePlugin first = First(), second = Second();
    first.GoesBackWithB = second.GoesBackWithB = true;
    second.Summary = "On";
    bool open = false, list = true, fresh = false, again = false, closed = true, held = true, released = false;
    Run({ first, second }, [&](u64 ms)
    {
        // b is held for longer the first time, and the last time
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 5500, HidNpadButton_Down) | Press(ms, 6000, HidNpadButton_A) | (ms >= 7000 && ms < 7500 ? (u64)HidNpadButton_B : 0) |
                               Press(ms, 8000, HidNpadButton_A) | Press(ms, 9000, HidNpadButton_B) | (ms >= 9500 && ms < 10000 ? (u64)HidNpadButton_B : 0);
        FakePlugin& plugin = *g_Console.Plugins[1];
        if (ms > 6500 && ms < 7000)
        {
            open = IsMenuShown(200) && !IsOwnMenuShown();
            plugin.Summary = "Off";
        }
        if (ms > 7200 && ms < 8000)
            list &= IsOwnMenuShown() && !IsMenuShown(200) && g_Console.Blocked;
        if (ms > 7200 && ms < 7300)
            fresh = strcmp(g_Plugins[1].Summary, "Off") == 0;
        if (ms > 8500 && ms < 9000)
            again = IsMenuShown(200);
        if (ms > 9700)
            closed &= !IsOwnMenuShown() && !IsMenuShown(100) && !IsMenuShown(200);
        if (ms > 9700 && ms < 10000)
            held &= g_Console.Blocked;
        released = !g_Console.Blocked;
        return ms < 10500;
    });
    Check(open && list, "a plugin can go back to the list that it was opened from, which stays open while b is held");
    Check(fresh, "it shows what the plugins do now");
    Check(again, "the plugin still has the highlight there");
    Check(closed && held && released, "b in the list closes it, and the game doesn't get that");

    open = closed = false;
    Run({ first }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 6000, HidNpadButton_B);
        g_Console.In.Chat = HoldC(ms, 5000);
        if (ms > 5500 && ms < 6000)
            open = IsMenuShown(100);
        if (ms > 6300)
            closed = !IsMenuShown(100) && !IsOwnMenuShown() && !g_Console.Blocked;
        return ms < 6500;
    });
    Check(open && closed, "without a list before it, going back closes the menu");

    // chosen from the list once, and then opened with c
    open = closed = false;
    Run({ first, second }, [&](u64 ms)
    {
        g_Console.Settings = "hold_c = second\n";
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 5500, HidNpadButton_A) | Press(ms, 6000, OpenCombo) | Press(ms, 8000, HidNpadButton_B);
        g_Console.In.Chat = ms > 6500 && ms < 7200;
        if (ms > 7500 && ms < 8000)
            open = IsMenuShown(200);
        if (ms > 8300)
            closed = !IsMenuShown(200) && !IsOwnMenuShown() && !g_Console.Blocked;
        return ms < 8500;
    });
    Check(open && closed, "also if holding c opened it");
}

static void TestList()
{
    FakePlugin first = First(), second = Second(), older = First();
    first.Title = "Zebra";
    first.Summary = "On";
    first.Dot = OverlayDot_Good;
    second.Title = "ant";
    second.Summary = "On";
    second.Dot = OverlayDot_Error; // isn't part of its message, only of what that is rounded up to
    second.DoneSize = 48;
    older.Name = "older";
    older.Version = LinkVersion_NoMouse;
    bool quiet = true, asked = false, shown = false, is_gray = false, updated = false, again = false, connected = false;
    Run({ first, second, older }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 8000, HidNpadButton_Down) | Press(ms, 8200, HidNpadButton_Down) | Press(ms, 8500, HidNpadButton_A) |
                               Press(ms, 10000, OpenCombo) | Press(ms, 11000, OpenCombo) | Press(ms, 12000, HidNpadButton_A);
        FakePlugin& plugin = Plugin0();
        const bool is_list = ms > 5500 && ms < 8500;
        if (ms < 5000 || (ms > 9000 && ms < 11000))
            quiet &= !plugin.Last.Describe;
        if (ms > 5040 && ms < 5100)
            asked = plugin.Last.Describe;
        if (is_list && ms < 6000)
        {
            shown = strcmp(g_Plugins[0].Summary, "On") == 0 && g_Plugins[0].Dot == OverlayDot_Good;
            is_gray = strcmp(g_Plugins[1].Summary, "On") == 0 && g_Plugins[1].Dot == OverlayDot_None;
        }
        if (ms > 6000)
        {
            plugin.Summary = "Off";
            plugin.Dot = OverlayDot_None;
        }
        if (is_list)
            updated = strcmp(g_Plugins[0].Summary, "Off") == 0 && g_Plugins[0].Dot == OverlayDot_None;
        if (ms > 9000 && ms < 9900)
            connected = plugin.Last.Menu && IsHudShown(200) && strcmp(g_Plugins[2].GetTitle(), "older") == 0;
        again = plugin.Last.Menu;
        return ms < 13000;
    });
    Check(connected, "the list is sorted by title, and plugins built for 0.9.1 are in it with their name");
    Check(asked && quiet, "plugins are asked what's next to their title as soon as the list opens, and not without it");
    Check(shown && updated, "and it changes while the list is open, with its dot");
    Check(is_gray, "the text of plugins built for 0.10.0 has no dot");
    Check(again, "the next time, the highlight is on the plugin that was chosen the last time");
}

static void TestDetails()
{
    FakePlugin first = First(), second = Second(), older = HudOnly();
    first.PluginVersion = "1.2.3";
    first.Author = "somebody";
    first.Repository = "github.com/somebody/first";
    second.PluginVersion = std::string(16, '1');
    second.Repository = std::string(64, 'r');
    // like a plugin built for 0.10.0, whose message is a few bytes too large
    older.Title = "Older";
    older.PluginVersion = older.Author = older.Repository = "not in the message";
    older.InfoSize = 80;
    bool said = false, cut = false, none = false, page = false, list = false, again = false, moved = false, tapped = false;
    Run({ first, second, older }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 5500, HidNpadButton_Down) | Press(ms, 5700, HidNpadButton_Down) | Press(ms, 6000, HidNpadButton_A) |
                               Press(ms, 7000, HidNpadButton_B) | Press(ms, 8000, HidNpadButton_A) | Press(ms, 8500, HidNpadButton_Down);
        g_Console.In.Touching = ms > 9000 && ms < 9100;
        if (g_Console.In.Touching)
        {
            const ImGuiWindow* window = ImGui::FindWindowByName("nx2-imgui");
            g_Console.In.TouchX = window->WorkRect.Min.x + 50;
            g_Console.In.TouchY = GetPageTop() + 2.5f * Theme::RowHeight; // on the third plugin
        }
        if (ms == 0 || !g_Plugins[2].IsConnected())
            return ms < 4000;
        const LinkConnect &a = g_Plugins[0].Info, &b = g_Plugins[1].Info, &c = g_Plugins[2].Info;
        said = a.PluginVersion == first.PluginVersion && a.Author == first.Author && a.Repository == first.Repository;
        cut = strlen(b.PluginVersion) == 15 && b.Author[0] == 0 && strlen(b.Repository) == 63;
        none = strcmp(c.Title, "Older") == 0 && c.PluginVersion[0] == 0 && c.Author[0] == 0 && c.Repository[0] == 0;
        if (ms > 6500 && ms < 7000)
            page = g_Page == Page_Details && IsOwnMenuShown() && GetItems(false).size() == 3 && g_DetailsOf == "first";
        if (ms > 7500 && ms < 8000)
            list = g_Page == Page_List && IsOwnMenuShown();
        if (ms > 8300 && ms < 8500)
            again = g_Page == Page_Details;
        if (ms > 8800 && ms < 9000)
            moved = g_DetailsOf == "hud only";
        tapped = g_DetailsOf == "second";
        return ms < 9500;
    });
    Check(said && cut, "plugins say their version, author and repository, and can leave them out");
    Check(none, "plugins built for 0.10.0 have none, but still a title");
    Check(page, "the details are of all plugins, also those without a menu");
    Check(moved && tapped, "they show the plugin with the highlight, or the one that was tapped");
    Check(list && again, "b goes back to the list, with the highlight on the details");

    std::vector<FakePlugin> plugins;
    for (char c = 'A'; c <= 'L'; c++)
        plugins.push_back({ std::string("Plugin ") + c, DrawBoxMenu<100> });
    bool dragged = false, selected = false, reopened = false;
    Run(std::move(plugins), [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 1000, OpenCombo) | Press(ms, 4000, HidNpadButton_B);
        const bool opens = (ms >= 2000 && ms < 2100) || (ms >= 4500 && ms < 4600);
        const bool drags = ms >= 2500 && ms < 3000, taps = (ms >= 3500 && ms < 3600) || (ms >= 5000 && ms < 5100);
        g_Console.In.Touching = opens || drags || taps;
        if (g_Console.In.Touching)
        {
            const ImRect area = ImGui::FindWindowByName("nx2-imgui")->WorkRect;
            g_Console.In.TouchX = area.Min.x + 50;
            g_Console.In.TouchY = opens ? area.Max.y - 34 : GetPageTop() + 0.5f * Theme::RowHeight;
            if (drags)
                g_Console.In.TouchY += 2 * Theme::RowHeight * ImMax(0.0f, 1 - (ms - 2500) / 400.0f);
        }
        if (ms > 3200 && ms < 3500)
            dragged = g_Page == Page_Details && g_DetailsOf == "Plugin A";
        if (ms > 3700 && ms < 4000)
            selected = g_DetailsOf == "Plugin C";
        if (ms > 5200)
            reopened = g_Page == Page_Details && g_DetailsOf == "Plugin A";
        return ms < 5400;
    });
    Check(dragged && selected, "dragging the details list keeps the selection until a tap chooses a visible plugin");
    Check(reopened, "after reopening details, tapping the top row chooses the first plugin again");

    // everything as long as it can be
    FakePlugin longest = First();
    longest.Title = longest.Author = std::string(31, 'M');
    longest.PluginVersion = std::string(15, 'M');
    longest.Repository = std::string(63, 'M');
    bool fits = false, goes_on = false;
    Run({ longest, second }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 1000, OpenCombo) | Press(ms, 1500, HidNpadButton_Down) | Press(ms, 1700, HidNpadButton_Down) | Press(ms, 2000, HidNpadButton_A) | Press(ms, 3000, HidNpadButton_Down);
        g_Console.In.Touching = ms >= 2500 && ms < 2600;
        if (g_Console.In.Touching)
        {
            const auto& windows = ImGui::GetCurrentContext()->Windows;
            const ImGuiWindow* panel = *std::find_if(windows.begin(), windows.end(), [](const ImGuiWindow* window) { return strstr(window->Name, "/details") != nullptr; });
            fits = g_DetailsOf == "first" && panel->ScrollMax.y == 0;
            g_Console.In.TouchX = panel->InnerRect.GetCenter().x;
            g_Console.In.TouchY = panel->InnerRect.GetCenter().y;
        }
        goes_on = g_DetailsOf == "second";
        return ms < 3500;
    });
    Check(fits, "the longest details fit without scrolling");
    Check(goes_on, "after a tap on them, the d-pad still goes on in the list");
}

static void WriteLog(const char* name, const std::string& text)
{
    FILE* f = fopen((std::string("sdmc:/logs/") + name + ".log").c_str(), "wb");
    Check(f != nullptr && fwrite(text.data(), 1, text.size(), f) == text.size() && fclose(f) == 0, "the log of the test could be written");
}

static void TestLog()
{
    char folder[] = "/tmp/overlay_test_XXXXXX";
    if (mkdtemp(folder) == nullptr || chdir(folder) != 0 || mkdir("sdmc:", 0700) != 0 || mkdir("sdmc:/logs", 0700) != 0)
        return Check(false, "a folder for the test could be made");
    std::string lines;
    for (int i = 0; i < 3000; i++)
        lines += "    1.00 line " + std::to_string(i) + '\n';
    WriteLog("first", lines);
    WriteLog("hud only", "");
    FakePlugin first = First();
    first.Title = "A title"; // it is the first in the list
    bool shown = false, at_end = false, scrolled = false, back = false, moved = false, last = false, missing = false, empty = false, list = false;
    float details_top = 0, log_top = -1;
    Run({ first, Second(), HudOnly() }, [&](u64 ms)
    {
        if (ms > 2300 && ms < 3000)
            (g_Page == Page_Log ? log_top : details_top) = ImGui::FindWindowByName("nx2-imgui")->Pos.y;
        g_Console.In.Buttons = Press(ms, 1000, OpenCombo) | Press(ms, 1500, HidNpadButton_Down) | Press(ms, 1700, HidNpadButton_Down) | Press(ms, 2000, HidNpadButton_A) |
                               Press(ms, 2500, HidNpadButton_X) | (ms >= 3000 && ms < 3500 ? HidNpadButton_Up : 0) | Press(ms, 4000, HidNpadButton_B) | Press(ms, 4250, HidNpadButton_Down);
        // the plugins without lines, one after the other
        g_Console.In.Touching = (ms >= 4500 && ms < 4600) || (ms >= 6000 && ms < 6100);
        if (g_Console.In.Touching)
        {
            const ImRect area = ImGui::FindWindowByName("nx2-imgui")->WorkRect;
            g_Console.In.TouchX = area.Min.x + 50;
            g_Console.In.TouchY = GetPageTop() + (ms < 5000 ? 1.5f : 2.5f) * Theme::RowHeight;
        }
        g_Console.In.Buttons |= Press(ms, 5000, HidNpadButton_X) | Press(ms, 5500, HidNpadButton_B) | Press(ms, 6500, HidNpadButton_X) | Press(ms, 7000, HidNpadButton_B) |
                                Press(ms, 7500, HidNpadButton_B);
        const ImGuiWindow* text = nullptr;
        if (ImGui::GetCurrentContext() != nullptr)
            for (const ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
                if (strstr(window->Name, "/Text_") != nullptr && window->WasActive)
                    text = window;
        if (ms > 2800 && ms < 3000 && text)
        {
            shown = g_Page == Page_Log && g_Log.Title == "A title" && g_Log.Path == "End of /logs/first.log" && !g_Log.Problem;
            at_end = text->ScrollMax.y > 0 && text->Scroll.y == text->ScrollMax.y;
        }
        if (ms > 3600 && ms < 4000 && text)
            scrolled = text->Scroll.y < text->ScrollMax.y;
        if (ms > 4150 && ms < 4250)
            back = g_Page == Page_Details && g_DetailsOf == "first";
        if (ms > 4400 && ms < 4500)
            moved = g_DetailsOf == "hud only";
        if (ms > 7200 && ms < 7500)
            last = g_Page == Page_Details && g_DetailsOf == "second";
        if (ms > 5200 && ms < 5500)
            empty = g_Page == Page_Log && g_Log.Path == "/logs/hud only.log" && g_Log.Problem && strstr(g_Log.Problem, "empty");
        if (ms > 6700 && ms < 7000)
            missing = g_Page == Page_Log && g_Log.Path == "/logs/second.log" && g_Log.Problem && strstr(g_Log.Problem, "no log");
        if (ms > 7700)
            list = g_Page == Page_List && IsOwnMenuShown();
        return ms < 8000;
    });
    Check(shown, "x opens the log of the plugin with the highlight");
    Check(at_end && scrolled, "it starts at the newest lines, and the d-pad scrolls up");
    Check(details_top == log_top, "the window stays where it is, although the log is higher than the details");
    Check(back && last, "b goes back to the details of the same plugin");
    Check(moved, "and the d-pad goes on from it in the list");
    Check(empty && missing, "it says if the log is empty, or if there's none");
    Check(list, "b still goes from the details to the list");

    LinkConnect info = {};
    strcpy(info.Name, "first");
    ReadLog(info);
    // without the 4 spaces before each time
    const size_t first_line = g_Log.Text.find("line ") + 5;
    std::string expected;
    for (int i = atoi(g_Log.Text.c_str() + first_line); i < 3000; i++)
        expected += (expected.empty() ? "1.00 line " : "\n1.00 line ") + std::to_string(i);
    Check(expected.size() > MaxLogSize * 3 / 4 && g_Log.Text == expected && g_Log.Path == "End of /logs/first.log", "of a long log, only whole lines from the end are shown, and it says so");
    WriteLog("first", "    9.50 a\n   10.00 b\n");
    ReadLog(info);
    Check(g_Log.Text == " 9.50 a\n10.00 b" && g_Log.Path == "/logs/first.log", "the times stay aligned without the spaces that all lines have");
    WriteLog("first", "    9.50 a\nb\n\n   10.00 c\n");
    ReadLog(info);
    Check(g_Log.Text == "    9.50 a\nb\n\n   10.00 c", "a message with several lines isn't changed");
    if (chdir("/") != 0 || system((std::string("rm -r ") + folder).c_str()) != 0)
        Check(false, "the folder of the test could be removed");
}

static void TestUpdates()
{
    // the third setting opens Updates
    const auto run = [](UpdateState state, std::function<bool(u64 ms)> script)
    {
        g_FakeUpdater = { .State = state, .Version = "1.0.0", .Size = 1000 };
        Run({ First(), Second() }, [&](u64 ms)
        {
            g_Console.In.Buttons = OpenSettings(ms) | Press(ms, 2150, HidNpadButton_Down) | Press(ms, 2300, HidNpadButton_Down) | Press(ms, 2500, HidNpadButton_A);
            return script(ms);
        });
    };
    const auto press_first = [](u64 ms) { g_Console.In.Buttons |= Press(ms, 3000, HidNpadButton_A); return ms < 3500; };
    run(UpdateState_Unknown, [](u64 ms) { return ms < 2400; });
    Check(g_Updates == "open exit", "opening Settings doesn't look for updates by itself");
    run(UpdateState_Unknown, [](u64 ms) { return ms < 3000; });
    Check(g_Updates == "open check exit", "opening Updates checks for a newer version");
    run(UpdateState_Newest, press_first);
    Check(g_Updates == "open check exit", "which can be done again on its page");
    run(UpdateState_Checking, press_first);
    Check(g_Updates == "open exit" && !g_Host.Settings.ChecksDaily, "but not while it looks, and the button keeps the highlight");
    run(UpdateState_Available, press_first);
    Check(g_Updates == "open install exit", "a newer one can be installed");
    run(UpdateState_Downloading, press_first);
    Check(g_Updates == "open cancel exit", "a download can be cancelled");
    run(UpdateState_Installing, press_first);
    Check(g_Updates == "open exit", "but not once it replaces files");
    run(UpdateState_Installed, press_first);
    Check(g_Updates == "open restart exit", "after that, the plugins can be restarted");
    run(UpdateState_Available, [](u64 ms) { g_Console.In.Buttons |= Press(ms, 3000, HidNpadButton_Down) | Press(ms, 3300, HidNpadButton_A); return ms < 3800; });
    Check(g_Host.Settings.ChecksDaily, "the daily check can be turned on");

    // on the list and in Settings
    const auto count_marks = [&](UpdateState state, bool failed = false)
    {
        const ImU32 color = failed ? Theme::ErrorColor.Dark : Theme::GoodColor.Dark;
        const auto is_marked = [&]
        {
            const ImGuiWindow* window = ImGui::FindWindowByName("nx2-imgui");
            const ImVector<ImDrawVert>& vertices = window->DrawList->VtxBuffer;
            return std::any_of(vertices.begin(), vertices.end(), [&](const ImDrawVert& v) { return v.col == color; });
        };
        bool list = false, settings = false;
        run(state, [&](u64 ms)
        {
            if (failed)
                g_FakeUpdater.Error = "Can't write to the SD card";
            if (ms > 1300 && ms < 1400)
                list = g_Page == Page_List && is_marked();
            if (ms > 2150 && ms < 2250)
                settings = g_Page == Page_Settings && is_marked();
            return ms < 2300;
        });
        return list + settings;
    };
    Check(count_marks(UpdateState_Available) == 2 && count_marks(UpdateState_Installed) == 2, "a dot on Settings and on Updates shows that there is something to do");
    Check(count_marks(UpdateState_Newest) == 0 && count_marks(UpdateState_Downloading) == 0, "but not while there isn't");
    Check(count_marks(UpdateState_Available, true) == 2 && count_marks(UpdateState_Installed, true) == 2, "a failed update or restart marks both places in red");

    bool after_drag = false;
    run(UpdateState_Newest, [&](u64 ms)
    {
        const bool drags = ms >= 3000 && ms < 3300, taps = ms >= 3600 && ms < 3700;
        g_Console.In.Touching = drags || taps;
        if (g_Console.In.Touching)
        {
            const ImRect area = ImGui::FindWindowByName("nx2-imgui")->WorkRect;
            g_Console.In.TouchX = area.Min.x + 40 + (drags ? (ms - 3000) / 4 : 0);
            g_Console.In.TouchY = area.Max.y - Theme::RowHeight / 2;
        }
        if (ms > 3400 && ms < 3600)
            after_drag = g_Host.Settings.ChecksDaily;
        return ms < 3900;
    });
    Check(!after_drag && g_Host.Settings.ChecksDaily, "dragging across the daily check does nothing and tapping its label turns it on");

    bool page = false, list = false, again = false, reopened = true, details = false;
    run(UpdateState_Newest, [&](u64 ms)
    {
        g_Console.In.Buttons |= Press(ms, 3000, HidNpadButton_B) | Press(ms, 4000, HidNpadButton_A) | Press(ms, 5000, HidNpadButton_B) |
                               Press(ms, 5300, HidNpadButton_B) | Press(ms, 5600, HidNpadButton_Left) | Press(ms, 5900, HidNpadButton_A) | Press(ms, 6500, OpenCombo) | Press(ms, 7500, OpenCombo);
        if (ms > 2700 && ms < 3000)
            page = g_Page == Page_Updates;
        if (ms > 3500 && ms < 4000)
            list = g_Page == Page_Settings && IsOwnMenuShown();
        if (ms > 4500 && ms < 5000)
            again = g_Page == Page_Updates;
        if (ms > 6200 && ms < 6500)
            details = g_Page == Page_Details;
        reopened = g_Page != Page_List;
        return ms < 8000;
    });
    Check(page && list && again, "b goes back to Settings, with the highlight on Updates");
    Check(details, "back from Settings and left goes to Plugin details");
    Check(!reopened, "the menu always opens with the list");

    page = list = false;
    g_FakeUpdater = { .State = UpdateState_Available, .Version = "1.0.0", .Size = 1000 };
    Run({ First(), Second() }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 1000, OpenCombo) | Press(ms, 2500, HidNpadButton_ZR) | Press(ms, 3500, HidNpadButton_ZR) | Press(ms, 4500, HidNpadButton_ZR) | Press(ms, 5500, HidNpadButton_ZR);
        if (ms > 2400 && (ms % 1000 == 400 || ms % 1000 == 416))
            if (const ImGuiWindow* window = ImGui::FindWindowByName("nx2-imgui"))
            {
                // Settings, Updates, the button to install, and back
                const ImRect area = window->WorkRect;
                const bool is_back = ms > 5000;
                g_Console.In.Mouse = MouseSide_Right;
                g_Console.In.MouseX = is_back ? area.Max.x - 20 : ms < 3000 ? area.Max.x - 100 : area.GetCenter().x;
                g_Console.In.MouseY = is_back ? window->Pos.y + Theme::WindowPadding + Theme::ControlHeight / 2 : ms < 4000 ? area.Max.y - 24 : GetPageTop() + 30;
            }
        if (ms > 4000 && ms < 4500)
            page = g_Page == Page_Updates && g_Updates == "open ";
        list = g_Page == Page_Settings;
        return ms < 6200;
    });
    Check(page && list && g_Updates == "open install exit", "the pages work with the mouse too");
}

// like a real plugin, it tries to connect every 3 seconds until it's stopped
static void RetryRefused(FakePlugin& plugin, u64 ms, u64* next)
{
    if (ms < *next)
        return;
    *next = ms + 3000;
    if (std::exchange(plugin.IsRefused, false))
    {
        plugin.Session = INVALID_HANDLE;
        SendControl(Hen_CreateSession);
    }
}

static void TestRefusedPlugins()
{
    const auto is_known = [] { return std::any_of(g_RefusedPlugins, g_RefusedPlugins + MaxPlugins, [](const RefusedPlugin& plugin) { return plugin.IsRunning() && strcmp(plugin.Info.GetTitle(), "Newer") == 0; }); };
    FakePlugin newer = First();
    newer.Name = "newer";
    newer.Title = "Newer";
    newer.Version = LinkVersion + 1;

    // the list is second, Newer
    bool known = true, list = false, updates = false, installs = false, back = false, again = false, forgotten = false, alone = false;
    u64 next = 1000;
    g_FakeUpdater = { .Version = "1.0.0", .Size = 1000 };
    Run({ newer, Second() }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5300, HidNpadButton_Down) | Press(ms, 6000, HidNpadButton_A) | Press(ms, 7000, HidNpadButton_A) |
                               Press(ms, 8000, HidNpadButton_B) | Press(ms, 9000, HidNpadButton_A) | Press(ms, 10000, OpenCombo);
        g_Console.In.Chat = HoldC(ms, 5000) || HoldC(ms, 27000);
        if (ms < 14000)
            RetryRefused(Plugin0(), ms, &next);
        if (ms > 100 && ms < 14000)
            known &= is_known();
        const bool is_page = g_Page == Page_Refused;
        if (ms > 5500 && ms < 6000)
            list = IsOwnMenuShown() && !IsMenuShown(200) && !is_page && g_Updates == "open ";
        if (ms > 6500 && ms < 7000)
        {
            updates = is_page && g_Updates == "open check ";
            g_FakeUpdater.State = UpdateState_Available;
        }
        if (ms > 7500 && ms < 8000)
            installs = is_page && g_Updates == "open check install ";
        if (ms > 8500 && ms < 9000)
            back = !is_page && IsOwnMenuShown();
        if (ms > 9500 && ms < 10000)
            again = is_page;
        if (ms > 26000)
            forgotten = !is_known();
        alone = IsMenuShown(200);
        return ms < 28000;
    });
    Check(known, "the overlay knows which plugins need a newer one, for as long as they run");
    Check(list, "the menu opens with the list then, even if only one plugin works");
    Check(updates && installs, "their page looks for an update, and can install it");
    Check(back && again, "b goes back to the list, with the highlight on that plugin");
    Check(forgotten && alone, "once it's stopped, the only plugin opens without the list again");
}

template <int Y>
static void DrawWindowAt()
{
    ImGui::SetNextWindowPos(ImVec2(100, Y));
    ImGui::SetNextWindowSize(ImVec2(200, 100));
    ImGui::Begin("menu");
    ImGui::BeginChild("list");
    ImGui::SetScrollY(1);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(pos.x, pos.y + 10), ImVec2(pos.x + 150, pos.y + 30), IM_COL32_WHITE);
    ImGui::Dummy(ImVec2(0, 200));
    ImGui::EndChild();
    ImGui::End();
}

static void TestWindowPosition()
{
    bool solid = true, sharp = true;
    const auto check = [&](void (*draw)())
    {
        Run({ { "menu", draw } }, [&](u64 ms)
        {
            g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 6000, HidNpadButton_A);
            if (ms < 6900)
                return true;
            std::set<u32> alphas, colors;
            for (int row = 0; row < ScreenHeight; row++)
                alphas.insert(g_Console.Shown[row * ScreenWidth + 300] >> 24);
            for (int y = 138; y < 175; y++)
                for (int row = y * ScreenHeight / 720; row <= y * ScreenHeight / 720 + 1; row++)
                    colors.insert(g_Console.Shown[row * ScreenWidth + 300]);
            solid &= alphas == std::set<u32>{ 0, 255 };
            sharp &= colors.size() == 2 && colors.contains(IM_COL32_WHITE);
            return false;
        });
    };
    check(DrawWindowAt<100>);
    check(DrawWindowAt<101>);
    Check(solid, "the game doesn't show through a window, wherever it is");
    Check(sharp, "a box in it is sharp, however the list is scrolled");
}

static void TestTouchingList()
{
    static constexpr int Count = 14;
    // which plugin opens after a finger was at from, moved to y, and then tapped there
    const auto find_opened = [](int count, float from, float y)
    {
        bool early = false;
        int opened = -1;
        std::vector<FakePlugin> plugins;
        for (int i = 0; i < count; i++)
            plugins.push_back({ "plugin " + std::to_string(i), DrawBoxMenu<100> });
        Run(plugins, [&](u64 ms)
        {
            g_Console.In.Buttons = Press(ms, 5000, OpenCombo);
            const bool drags = from != y && ms >= 6000 && ms < 6500, taps = ms >= 7000 && ms < 7100;
            g_Console.In.Touching = drags || taps;
            g_Console.In.TouchX = 640;
            g_Console.In.TouchY = drags ? from + (y - from) * ImMin((ms - 6000) / 400.0f, 1.0f) : y;
            for (int i = 0; i < count; i++)
                if (g_Console.Plugins[i]->Last.Menu)
                {
                    early |= ms < 7000;
                    opened = i;
                }
            return ms < 7500;
        });
        return early ? -1 : opened;
    };
    Check(find_opened(2, 320, 320) == 0 && find_opened(2, 370, 370) == 1, "a tap opens the menu of that plugin");
    const int before = find_opened(Count, 200, 200), after = find_opened(Count, 300, 200);
    Check(before >= 0 && after > before, "a long list can be dragged without opening one");

    bool points = false;
    int opened = -1;
    Run({ { "first", DrawBoxMenu<100> }, { "second", DrawBoxMenu<100> } }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 7000, HidNpadButton_ZR);
        g_Console.In.Mouse = ms >= 6000 ? MouseSide_Right : MouseSide_None;
        g_Console.In.MouseX = 640;
        g_Console.In.MouseY = 370;
        for (int i = 0; i < 2; i++)
            if (g_Console.Plugins[i]->Last.Menu)
            {
                opened = i;
                points = g_Console.Plugins[i]->Last.Input.Mouse == MouseSide_Right && g_Console.Plugins[i]->Last.Input.MouseY == 370;
            }
        return ms < 7500;
    });
    Check(opened == 1 && points, "a click does too, and the plugin gets the mouse");
}

static void DrawLargeMenu()
{
    for (int i = 0; i < 4000; i++)
        ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(995, 395), ImVec2(1005, 405), IM_COL32_WHITE);
}

static void TestBrokenPlugins()
{
    bool before = false, after = false;
    Run({ First(), Second() }, [&](u64 ms)
    {
        if (ms < 5000)
            before = IsHudShown(100) && IsHudShown(200);
        else if (g_Console.Messages.empty() && before && g_Plugins[0].Session != INVALID_HANDLE)
            Crash(Plugin0());
        after = !IsHudShown(100) && IsHudShown(200);
        return ms < 6000;
    });
    Check(before && after, "when a plugin crashes, its hud goes away and the others stay");

    bool open = false;
    Run({ First() }, [&](u64 ms)
    {
        g_Console.In.Chat = HoldC(ms, 5000);
        if (ms > 5500 && ms < 6000)
            open = IsMenuShown(100) && g_Console.Blocked;
        Plugin0().Stops = ms >= 6000;
        return ms < 7000;
    });
    Check(open && !g_Console.ScreenOpen && !g_Console.Blocked, "when its menu is open, that closes and the game gets the input back");

    bool others = false, closed = false, opened = false;
    int requests = 0;
    Run({ First(), Second() }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 6000, HidNpadButton_A) | Press(ms, 9000, OpenCombo);
        if (ms > 6500 && ms < 7000)
            opened = IsMenuShown(100);
        Plugin0().Hangs = ms > 7000;
        if (ms > 7500 && requests == 0)
            requests = g_Console.Plugins[1]->Requests;
        if (ms < 8900)
            others = IsHudShown(200) && g_Console.Blocked;
        closed = !g_Console.Blocked && !IsMenuShown(100) && IsHudShown(200);
        return ms < 10000;
    });
    Check(opened, "a chooses the first plugin in the list");
    Check(others && g_Console.Plugins[1]->Requests >= requests + 4, "a plugin that hangs doesn't stop the others");
    Check(closed, "its menu can still be closed");

    Run({ First(), Second() }, [&](u64 ms)
    {
        if (ms > 5000)
            Plugin0().Damage = [](u8* memory, LinkDone*) { ((PictureHeader*)memory)->VtxCount = 1; };
        after = !IsHudShown(100) && IsHudShown(200);
        return ms < 6000;
    });
    Check(after && g_Console.Log.find("disconnected first") != std::string::npos, "a plugin that sends a broken picture is disconnected, and the log says so");
    Run({ First(), Second() }, [&](u64 ms)
    {
        if (ms > 5000)
            Plugin0().Damage = [](u8*, LinkDone* done) { done->PictureSize = LinkFirstMemorySize + 4; };
        after = !IsHudShown(100) && IsHudShown(200);
        return ms < 6000;
    });
    Check(after, "and one that sends more than there is");

    Run({ First(), Second() }, [&](u64 ms)
    {
        for (auto& plugin : g_Console.Plugins)
            if (ms > 5000)
                plugin->Damage = [](u8*, LinkDone* done) { done->PictureSize = LinkFirstMemorySize + 4; };
        // both come back once
        if (ms > 7000 && g_Console.Plugins.size() == 2)
        {
            g_Console.Plugins[0]->Session = g_Console.Plugins[1]->Session = 1000;
            for (FakePlugin plugin : { First(), Second() })
            {
                plugin.Damage = g_Console.Plugins[0]->Damage;
                AddPlugin(plugin);
            }
        }
        return ms < 9000;
    });
    const auto is_logged_once = [](const char* text) { return g_Console.Log.find(text) != std::string::npos && g_Console.Log.find(text) == g_Console.Log.rfind(text); };
    Check(is_logged_once("disconnected first") && is_logged_once("disconnected second"), "each broken plugin is logged, but not over and over");

    bool early = false, waiting = false, gone = false;
    Run({ First() }, [&](u64 ms)
    {
        g_Console.In.Chat = HoldC(ms, 5000) || HoldC(ms, 7000);
        Plugin0().Hangs = ms > 4900;
        const bool message = g_Console.Route && IsOwnMenuShown();
        early |= ms < 5300 && message;
        if (ms > 6000 && ms < 6900)
            waiting = message && g_Console.Blocked;
        gone = !g_Console.Blocked && !(g_Console.Route && message);
        return ms < 7500;
    });
    Check(!early && waiting && gone, "a menu that never comes shows a message instead, which can be closed");

    bool has_room = false, pressed = false;
    after = true;
    Run({ First() }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5500, HidNpadButton_A);
        g_Console.In.Chat = HoldC(ms, 5000);
        has_room = ms > 6000;
        if (ms > 4900)
            Plugin0().Damage = [&](u8*, LinkDone* done) { if (!has_room) *done = { 0, true, LinkProblem_NoMemory }; };
        pressed |= ms > 5400 && ms < 6000 && Plugin0().Last.Input.Buttons != 0;
        if (ms > 5700 && ms < 6000)
            after &= g_Console.Route && IsOwnMenuShown() && !IsMenuShown(100);
        opened = IsMenuShown(100) && !IsOwnMenuShown();
        return ms < 6500;
    });
    Check(after && opened, "a menu without enough memory shows a message until there is enough");
    Check(!pressed, "and gets no buttons while nobody sees it");

    // what b does in both messages
    const auto leaves = [&](std::vector<FakePlugin> plugins, bool hangs)
    {
        const bool is_direct = plugins.size() == 1;
        bool list = true, closed = false;
        waiting = pressed = false;
        Run(std::move(plugins), [&](u64 ms)
        {
            // without a list, a does nothing
            g_Console.In.Chat = is_direct && HoldC(ms, 5000);
            g_Console.In.Buttons = (is_direct ? 0 : Press(ms, 5000, OpenCombo)) | Press(ms, 5500, HidNpadButton_A) | (ms >= 7000 && ms < 7500 ? (u64)HidNpadButton_B : 0) | Press(ms, 8000, HidNpadButton_B);
            if (ms > 4900)
            {
                Plugin0().Hangs = hangs;
                if (!hangs)
                    Plugin0().Damage = [](u8*, LinkDone* done) { *done = { 0, true, LinkProblem_NoMemory }; };
            }
            if (ms > 6500 && ms < 7000)
                waiting = IsOwnMenuShown() && g_Host.MenuPlugin != nullptr;
            pressed |= ms > 7000 && Plugin0().Last.Input.Buttons != 0;
            if (ms > 7200 && ms < 8000)
                list &= is_direct ? !(g_Console.Route && IsOwnMenuShown()) : IsOwnMenuShown() && g_Host.MenuPlugin == nullptr && g_Console.Blocked;
            closed = ms > 8300 && !(g_Console.Route && IsOwnMenuShown()) && !g_Console.Blocked;
            return ms < 8500;
        });
        return waiting && list && closed && !pressed;
    };
    Check(leaves({ First(), Second() }, true) && leaves({ First(), Second() }, false), "b in these messages goes back to the list, and the plugin doesn't get it");
    Check(leaves({ First() }, true) && leaves({ First() }, false), "or closes the menu if it was opened without the list");

    FakePlugin old = First();
    old.Version = LinkVersion + 1;
    Run({ old, Second() }, [&](u64 ms) { after = !IsHudShown(100) && IsHudShown(200); return ms < 5000; });
    Check(after && Plugin0().IsRefused, "a plugin for another version isn't let in");

    old.Version = LinkVersion_FixedMemory;
    Run({ old, Second() }, [&](u64 ms) { after = IsHudShown(100) && IsHudShown(200); return ms < 5000; });
    Check(after && Plugin0().MemorySize == LinkMaxMemorySize, "but one for 0.6.0 to 0.8.0 is");
    old.Version = LinkVersion_NoMouse;
    Run({ old, Second() }, [&](u64 ms) { after = IsHudShown(100) && IsHudShown(200); return ms < 5000; });
    Check(after && Plugin0().MemorySize == LinkFirstMemorySize && Plugin0().Last.Status.Width == ScreenWidth, "and one for 0.9.0 and 0.9.1");
    old.Version = LinkVersion_NoImages;
    Run({ old, Second() }, [&](u64 ms) { after = IsHudShown(100) && IsHudShown(200); return ms < 5000; });
    Check(after && !Plugin0().IsRefused && Plugin0().Last.Status.Width == ScreenWidth, "and one for 0.10.0 to 0.11.1");

    Run({ { "large", DrawLargeMenu } }, [&](u64 ms)
    {
        g_Console.In.Chat = HoldC(ms, 1000);
        after = ms > 1500 && PixelAt(1000, 400) != 0;
        return ms < 2000;
    });
    Check(after && Plugin0().MemorySize > LinkFirstMemorySize && Plugin0().Requests > 10, "a plugin can share more memory for a large picture");
}

static int CountPixels(int x0, int y0, int x1, int y1)
{
    int count = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            count += PixelAt(x, y) != 0;
    return count;
}

static void DrawTextMenu()
{
    ImGui::GetForegroundDrawList()->AddText(ImVec2(100, 200), IM_COL32_WHITE, "some text");
}

static void DrawImageHud()
{
    static ImTextureData image;
    if (ImGui::GetCurrentContext()->UserTextures.empty())
    {
        image.~ImTextureData();
        new (&image) ImTextureData();
        image.Create(ImTextureFormat_RGBA32, 200, 200);
        for (int i = 0; i < 200 * 200; i++)
            ((ImU32*)image.Pixels)[i] = IM_COL32(1, 2, 3, 255);
        ImGui::RegisterUserTexture(&image);
    }
    ImGui::GetForegroundDrawList()->AddImage(image.GetTexRef(), ImVec2(400, 400), ImVec2(500, 500));
}

static void TestImages()
{
    const auto run = [](u64 room_at)
    {
        FakePlugin plugin = { "image", nullptr, DrawImageHud };
        plugin.HudIntervalMs = 1000;
        plugin.ImageSpace = 40000; // the image has 160 KB
        u64 shown_at = 0, asked_at = 0;
        Run({ plugin }, [&](u64 ms)
        {
            g_HasRoom = ms >= room_at;
            if (asked_at == 0 && Plugin0().Last.Hud)
                asked_at = ms;
            if (shown_at == 0 && g_Console.Route && PixelAt(450, 450) == IM_COL32(1, 2, 3, 255))
                shown_at = ms;
            return ms < 9000;
        });
        g_HasRoom = true;
        return std::tuple(asked_at, shown_at, Plugin0().Requests);
    };
    const auto [asked, early, requests] = run(0);
    Check(asked > 0 && early >= asked && early < asked + 500, "a hud doesn't wait for its interval until its images are there");
    Check(requests < 20, "but then it does again");
    const auto [first, late, more] = run(5000);
    Check(late >= 5000 && late < 7000 && more < 25, "an image comes once the overlay has memory for it");
    Check(g_Console.Log.find("can't show an image of image") != std::string::npos, "and the log says that there was none");
}

static void TestTiming()
{
    int pixels[2] = {};
    for (const bool slow : { false, true })
        Run({ { "text", DrawTextMenu } }, [&](u64 ms)
        {
            // closed before its first picture is done, with all the glyphs
            g_Console.In.Chat = HoldC(ms, 1000) || HoldC(ms, 4000);
            g_Console.In.Buttons = Press(ms, 1300, OpenCombo);
            Plugin0().DrawMs = slow && ms < 3000 ? 600 : 0;
            if (ms > 4500)
                pixels[slow] = CountPixels(100, 200, 300, 230);
            return ms < 5000;
        });
    Check(pixels[0] > 100 && pixels[1] == pixels[0], "text that came too late is still there the next time");

    int presses = 0;
    bool was_down = false, released = false;
    Run({ First() }, [&](u64 ms)
    {
        g_Console.In.Chat = HoldC(ms, 1000);
        g_Console.In.Buttons = Press(ms, 3100, HidNpadButton_A) | Press(ms, 3300, HidNpadButton_A);
        Plugin0().DrawMs = ms > 2900 && ms < 3500 ? 600 : 0;
        const bool down = Plugin0().IsKeyDown(ImGuiKey_GamepadFaceRight);
        presses += down && !was_down;
        was_down = down;
        released = !down;
        return ms < 4500;
    });
    Check(presses == 2 && released, "buttons that are pressed while a plugin is busy aren't lost");

    float longest = 0;
    RunPlugin([&](u64 ms)
    {
        g_Console.In.Chat = HoldC(ms, 1000) || HoldC(ms, 2000) || HoldC(ms, 62000);
        if (ms > 62000)
            longest = ImMax(longest, Plugin0().DeltaTime);
        return ms < 62500;
    });
    Check(longest > 0 && longest < 0.1f, "time doesn't jump when the menu opens again");
    longest = 0;
    Run({ First() }, [&](u64 ms)
    {
        g_Console.GameInFront = ms < 5000 || ms > 60000;
        if (ms > 60000)
            longest = ImMax(longest, Plugin0().DeltaTime);
        return ms < 66000;
    });
    Check(longest > 0 && longest < 0.7f, "and when the hud comes back");

    u64 pressed_at = 0;
    RunPlugin([&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 100, OpenCombo);
        g_Console.In.Capture = ms > 1000;
        if (g_Console.In.Capture && pressed_at == 0)
            pressed_at = g_Console.Ns;
        return ms < 1200;
    });
    Check(g_Console.HiddenAt >= pressed_at && g_Console.HiddenAt - pressed_at < 5000000, "it hides for screenshots right away");
}

// ---- notifications

static void SendNotification(LinkNotification notification, size_t size = sizeof(LinkNotification))
{
    FakeMessage message = { INVALID_HANDLE, 0, { MessageType_Request, LinkCommand_Notify } };
    memcpy(message.Content.Data, &notification, sizeof(notification));
    message.Content.Size = size;
    g_Console.ToSend.push_back(message);
    SendControl(Hen_CreateSession);
}

static int CountAnswers(bool succeeded)
{
    return std::count_if(g_Console.Answers.begin(), g_Console.Answers.end(), [&](const auto& answer) { return R_SUCCEEDED(answer.second) == succeeded; });
}

// the first one starts at 16. between the letters and the top edge. there is a shadow around it
static bool IsNotificationShown(int y = 20) { return g_Console.Route && PixelAt(640, y) >> 24 > 128; }

struct Seen
{
    u64  From, To, Ms; // when it was on screen, and for how long
    u64  LastMs, FirstMs; // of the first picture
    void Add(u64 ms, bool is_shown)
    {
        if (is_shown && From == 0)
            From = ms, FirstMs = ms - LastMs;
        if (is_shown)
        {
            To = ms;
            Ms += ms - LastMs;
        }
        LastMs = ms;
    }
};

// sends one after 5 seconds, and does something else in each picture
static Seen SeeNotification(LinkNotification notification, std::function<void(u64 ms)> action, std::vector<FakePlugin> plugins = {})
{
    Seen seen = {};
    bool was_sent = false;
    Run(std::move(plugins), [&](u64 ms)
    {
        g_Console.In = {};
        action(ms);
        if (ms >= 5000 && !std::exchange(was_sent, true))
            SendNotification(notification);
        seen.Add(ms, IsNotificationShown());
        return ms < 20000;
    });
    return seen;
}

static void TestNotifications()
{
    static constexpr LinkNotification note = { .Type = OverlayNotification_Good, .Title = "Save backed up", .Text = "Pepper Rally" };
    const auto is_near = [](u64 ms, u64 wanted) { return ms + 150 > wanted && ms < wanted + 150; };

    // the game runs for long, but there was no reason to look for it before
    bool blocked = false, answered = false, was_open = false, comes = false, leaves = false;
    int presents = 0;
    Seen seen = SeeNotification(note, [&](u64 ms)
    {
        const u32 alpha = g_Console.Route ? PixelAt(640, 24) >> 24 : 0;
        comes |= ms > 5000 && ms < 5300 && alpha > 0 && alpha < 255;
        leaves |= ms > 8700 && ms < 9100 && alpha > 0 && alpha < 255;
        if (ms < 5400)
            presents = -g_Console.Presents;
        else if (presents < 0 && ms > 8700)
            presents += g_Console.Presents;
        blocked |= g_Console.Blocked;
        was_open |= ms < 5000 && g_Console.Inits != 0;
        if (ms > 5000 && ms < 5080)
            answered = CountAnswers(true) == 1;
    });
    Check(is_near(seen.From, 5000) && is_near(seen.Ms, 4000), "a notification is on screen right away, for 4 seconds, without any plugin");
    Check(answered && !blocked, "its sender doesn't wait for that, and the game keeps its input");
    Check(!was_open && !g_Console.ScreenOpen && g_Console.Inits == 1, "the layer is only open for that time");
    Check(comes && leaves && presents == 0, "it fades in and out, and nothing is drawn in between");

    seen = SeeNotification({ .Type = OverlayNotification_Error, .Title = "Can't save" }, [](u64) {});
    Check(is_near(seen.Ms, 8000), "an error stays for longer");
    seen = SeeNotification({ .DurationMs = 1500, .Title = "Short" }, [](u64) {});
    Check(is_near(seen.Ms, 1500), "the sender can choose how long");

    seen = SeeNotification(note, [](u64 ms) { g_Console.GamePid = 0; g_Console.Locked = ms < 9000; });
    Check(seen.From >= 9000 && seen.From < 10500 && is_near(seen.Ms, 4000), "over the home menu too, but not before the console is unlocked");
    seen = SeeNotification(note, [](u64 ms) { g_Console.In.Home = ms > 6000 && ms < 6100; });
    Check(seen.To > 11000 && is_near(seen.Ms, 4000), "if home hides it, it comes back for the rest of its time");
    bool was_told = false;
    seen = SeeNotification(note, [&](u64 ms)
    {
        g_Console.GamePid = ms < 4000 ? 0 : 100;
        if (ms >= 4000 && !std::exchange(was_told, true))
            SendControl(Hen_Application);
    });
    Check(is_near(seen.From, 7000) && is_near(seen.Ms, 4000), "a game that just started gets a moment first");

    seen = SeeNotification(note, [](u64 ms) { if (ms < 5000) g_Console.FailedLooks = 1; });
    Check(is_near(seen.From, 5000) && is_near(seen.To, 9000) && is_near(seen.Ms, 4000), "a failed check for the game doesn't hide it again");

    int sent_twice = 0;
    seen = {};
    Run({}, [&](u64 ms)
    {
        if ((ms >= 5000 && sent_twice == 0) || (ms >= 6500 && sent_twice == 1))
        {
            sent_twice++;
            SendNotification({ .DurationMs = 1000, .Title = "one after another" });
        }
        seen.Add(ms, IsNotificationShown()); // not while it's more than half gone
        return ms < 12000;
    });
    Check(is_near(seen.From, 5000) && is_near(seen.To, 7500) && is_near(seen.Ms, 1800), "the next one doesn't wait because the last one is gone");

    // over a plugin's menu and hud, and over the list
    bool over_menu = false, over_list = false;
    seen = SeeNotification(note, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 1000, OpenCombo) | Press(ms, 1500, HidNpadButton_A) | Press(ms, 6000, OpenCombo) | Press(ms, 6500, OpenCombo);
        if (ms > 5200 && ms < 6000)
            over_menu = IsNotificationShown() && IsMenuShown(100) && !IsOwnMenuShown() && IsHudShown(200);
        if (ms > 7000 && ms < 8000)
            over_list = IsNotificationShown() && IsOwnMenuShown() && !IsMenuShown(100);
    }, { First(), Second() });
    Check(over_menu && over_list && is_near(seen.Ms, 4000), "it's on top of menus and huds, and they stay as they are");
    Check(IsOwnMenuShown() && !IsNotificationShown(), "and the list is still there after it");

    for (const u64 draw_ms : { 0, 5, 700 })
    {
        FakePlugin slow = First();
        slow.DrawMs = draw_ms;
        bool was_menu = false;
        seen = SeeNotification(note, [&](u64 ms)
        {
            g_Console.In.Buttons = Press(ms, 1000, OpenCombo) | Press(ms, 6000, HidNpadButton_A);
            was_menu |= ms > 6000 && ms < 8000 && IsMenuShown(100) && !IsOwnMenuShown();
        }, { slow, Second() });
        Check(was_menu && is_near(seen.Ms, 4000) && seen.To - seen.From == seen.Ms - seen.FirstMs, "it doesn't blink when a menu replaces the list");
    }

    // three at a time
    int sent = 0, answers = 0, refused = 0, most = 0;
    u64 end = 0;
    Run({}, [&](u64 ms)
    {
        // hen asks for one session after another
        for (int i = 0; ms >= 5000 && sent < 17 && i < 9; i++, sent++)
            SendNotification({ .DurationMs = 500, .Title = "one of many" });
        answers = CountAnswers(true);
        refused = CountAnswers(false);
        int shown = 0;
        for (const int y : { 20, 86, 152, 218 })
            shown += IsNotificationShown(y);
        most = std::max(most, shown);
        if (shown != 0)
            end = ms;
        return ms < 12000;
    });
    Check(answers == 16 && refused == 1, "16 can wait, the next one is refused");
    Check(most == 3 && end > 9000 && end < 10500, "three are shown at once, and then the next ones");

    // several at once. each is 56 high, and there are 10 between them
    int most_leaving = 0;
    bool is_together = false, is_covered = false;
    sent = 0;
    seen = {};
    Run({}, [&](u64 ms)
    {
        for (; ms >= 5000 && sent < 3; sent++)
            SendNotification({ .DurationMs = 1000, .Title = "at once" });
        const NotificationCards cards = Notifications_GetCards();
        if (g_Console.Route && cards.Count > 0)
        {
            const auto is_partly = [](const NotificationCard& card) { return card.Opacity > 0 && card.Opacity < 1; };
            if (ms > 5700)
                most_leaving = std::max(most_leaving, (int)std::count_if(cards.Cards, cards.Cards + cards.Count, is_partly));
            is_together |= ms < 5700 && cards.Count > 1 && is_partly(cards.Cards[0]) && cards.Cards[0].Opacity == cards.Cards[1].Opacity;
            is_covered |= ms > 5700 && cards.Count > 1 && cards.Cards[0].Opacity > 0.1f && cards.Cards[0].Opacity < 0.7f && PixelAt(640, 66) >> 24 > 200;
        }
        seen.Add(ms, IsNotificationShown(20));
        return ms < 9000;
    });
    Check(!is_together && most_leaving == 1, "several at once come and leave one after another");
    Check(!is_covered, "and don't cover the one that leaves");
    Check(is_near(seen.To, 6600), "that takes only a bit longer");

    bool is_wrong_sent = false, is_hud_shown = false;
    Run({ First() }, [&](u64 ms)
    {
        if (ms >= 5000 && !std::exchange(is_wrong_sent, true))
        {
            SendNotification({ .Text = "without a title" });
            SendNotification(note, 60);
            // gone before it said anything
            g_Console.ToSend.push_back({ INVALID_HANDLE, KERNELRESULT(ConnectionClosed), {} });
            SendControl(Hen_CreateSession);
        }
        is_hud_shown = IsHudShown(100);
        return ms < 6000;
    });
    Check(CountAnswers(false) == 2 && CountAnswers(true) == 0 && Notifications_IsEmpty(), "wrong messages are refused");
    Check(is_hud_shown, "and nobody else notices");
}

static void TestKaihen()
{
    bool blocked = false;
    RunPlugin([&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 100, OpenCombo);
        blocked = g_Console.Blocked && g_Console.ScreenOpen;
        return ms < 1000;
    });
    Check(blocked && !g_Console.Blocked && !g_Console.ScreenOpen, "kaihen can stop it with the menu open, and the game gets the input back");

    bool shown = false;
    int late = 0;
    Run({ First() }, [&](u64 ms)
    {
        if (ms > 4000 && late++ == 0)
            AddPlugin(Second());
        shown = IsHudShown(100) && IsHudShown(200);
        return ms < 6000;
    });
    Check(shown, "a plugin can come later");

    FakePlugin everywhere = Second();
    everywhere.HudOutsideGames = true;
    bool in_game = false, quick_settings = false, home_menu = false, no_game = false, lock_screen = true;
    Run({ First(), everywhere }, [&](u64 ms)
    {
        g_Console.GameInFront = ms < 5000;
        g_Console.GamePid = ms < 10000 ? 100 : 0;
        g_Console.Locked = ms > 15000 && ms < 17000;
        g_Console.In.Home = (ms > 5000 && ms < 5100) || (ms > 20000 && ms < 20800);
        const bool first = IsHudShown(100), second = IsHudShown(200);
        if (ms > 4000 && ms < 5000)
            in_game = first && second;
        if (ms > 9500 && ms < 10000)
            home_menu = !first && second && g_Console.PreferHome && !g_Console.Blocked;
        if (ms > 14500 && ms < 15000)
            no_game = !first && second && g_Console.PreferHome;
        if (ms > 16500 && ms < 17000)
            lock_screen = g_Console.Route;
        quick_settings = g_Console.Route;
        return ms < 25000;
    });
    Check(in_game && home_menu && no_game, "a hud can show outside games");
    Check(!lock_screen && quick_settings, "but not on the lock screen");

    bool off = false, on = false;
    Run({ First() }, [&](u64 ms)
    {
        Plugin0().HudShown = ms < 4000 || ms > 6000;
        if (ms > 5000 && ms < 6000)
            off = !IsHudShown(100);
        on = IsHudShown(100);
        return ms < 8000;
    });
    Check(off && on, "a plugin can turn its hud on again without its menu");

    Run({ { "one", nullptr, DrawBoxHud<100> }, { "two", nullptr, DrawHudWithText } }, [&](u64 ms)
    {
        // the second one is on without anything to show, until it's turned off. home closes the layer in between
        g_HasHudText = false;
        g_Console.In.Home = ms > 5000 && ms < 5100;
        g_Console.Plugins[1]->HudShown = ms < 10000;
        return ms < 13000;
    });
    std::string huds;
    for (size_t at = 0; (at = g_Console.Log.find("hud: ", at)) != std::string::npos; at++)
        huds += g_Console.Log.substr(at, g_Console.Log.find('\n', at) - at) + "; ";
    Check(huds == "hud: one, two; hud: one; " && g_Console.Inits == 2, "the log names the huds, but not again each time the layer opens");

    RunPlugin([](u64 ms)
    {
        // two touches and a stick on the home menu, then a touch and a button in the menu
        g_Console.In.Touching = (ms > 500 && ms < 700) || (ms > 1000 && ms < 1200) || (ms > 3000 && ms < 3200);
        g_Console.In.Buttons = ms > 1500 && ms < 1700 ? 1ull << 17 : 0; // HidNpadButton_StickLUp
        g_Console.In.Buttons |= ms > 3500 && ms < 3700 ? (u64)HidNpadButton_X : 0;
        g_Console.In.Buttons |= (ms > 2000 && ms < 2200) || (ms > 5000 && ms < 5200) ? (u64)OpenCombo : 0;
        return ms < 6000;
    });
    Check(g_Console.Log.find("input before: 2 touches, 1 stick moves, 3 buttons, held ") != std::string::npos
        && g_Console.Log.find("input while it was open: 1 touches, 0 stick moves, 4 buttons") != std::string::npos, "the log tells what input arrived, also while the menu was closed");
}

// ---- fades

template <int Id>
static void DrawFullMenu()
{
    ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(300, 100), ImVec2(980, 620), IM_COL32(Id, 0, 0, 255));
}

// how solid the middle of the screen is in each picture
struct Solidity
{
    std::vector<u32> Alphas;

    void Add()
    {
        const u32 alpha = g_Console.Route ? PixelAt(640, 360) >> 24 : 0;
        if (Alphas.empty() || Alphas.back() != alpha)
            Alphas.push_back(alpha);
    }
    bool IsFade(u32 from, u32 to) const
    {
        const bool in_order = from < to ? std::is_sorted(Alphas.begin(), Alphas.end()) : std::is_sorted(Alphas.rbegin(), Alphas.rend());
        return in_order && Alphas.size() >= 6 && Alphas.front() == from && Alphas.back() == to;
    }
};

static void TestFades()
{
    // with the picture of a plugin, and of the list
    for (const bool is_list : { false, true })
    {
        FakePlugin plugin = First();
        plugin.DrawMenu = DrawFullMenu<100>;
        Solidity opens, closes;
        bool released = false, hud = true, all_gone = false;
        Run({ plugin }, [&](u64 ms)
        {
            g_Console.In.Buttons = (is_list ? Press(ms, 5000, OpenCombo) : 0) | (is_list ? Press(ms, 6000, HidNpadButton_B) : 0);
            g_Console.In.Chat = !is_list && (HoldC(ms, 5000) || (ms >= 5700 && ms < 6050));
            if (ms > 4600 && ms < 5400)
                opens.Add();
            if (ms > 5600)
                closes.Add();
            // the game doesn't wait for the fade
            if (ms > 6000 && closes.Alphas.back() > 0 && closes.Alphas.back() < 255)
                released |= !g_Console.Blocked;
            if (ms > 4500)
                hud &= IsHudShown(100);
            all_gone = g_Host.Left.IsEmpty() && g_Host.Next.IsEmpty();
            return ms < 6500;
        });
        Check(opens.IsFade(0, 255) && closes.IsFade(255, 0) && all_gone, is_list ? "the list fades in and out" : "so does the menu of a plugin");
        Check(hud, "the hud stays as it is, also if it's in the same picture");
        Check(is_list || released, "the game has the input before the menu is gone");
    }

    FakePlugin older = First();
    older.DrawMenu = DrawFullMenu<100>;
    older.HasNoMarks = true;
    Solidity seen;
    bool hud = true;
    Run({ older }, [&](u64 ms)
    {
        g_Console.In.Chat = HoldC(ms, 5000);
        seen.Add();
        if (ms > 4500)
            hud &= IsHudShown(100);
        return ms < 5500;
    });
    Check(hud && seen.Alphas == std::vector<u32>{ 0, 255 }, "without knowing what is the hud, the menu of an older plugin is just there");
    older.DrawHud = nullptr;
    seen = {};
    Run({ older }, [&](u64 ms)
    {
        g_Console.In.Chat = HoldC(ms, 5000);
        seen.Add();
        return ms < 5500;
    });
    Check(seen.IsFade(0, 255), "but it fades too if it has none");

    // from the list to a plugin, back to the list, and to the settings
    FakePlugin first = { "first", DrawFullMenu<100> }, second = { "second", DrawFullMenu<200> };
    first.GoesBackWithB = true;
    const auto change_pages = [&](u64 draw_ms = 0)
    {
        first.DrawMs = draw_ms;
        u32 least = 255;
        std::set<u32> plugin_colors;
        bool is_there = false;
        Run({ first, second }, [&](u64 ms)
        {
            g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 5500, HidNpadButton_A) | Press(ms, 6000, HidNpadButton_B) | Press(ms, 6500, HidNpadButton_Down) |
                                   Press(ms, 6700, HidNpadButton_Down) | Press(ms, 6900, HidNpadButton_Right) | Press(ms, 7100, HidNpadButton_A);
            if (ms > 5400)
                least = std::min(least, PixelAt(640, 360) >> 24);
            if (ms > 5490 && ms < 5800)
                plugin_colors.insert(PixelAt(640, 360));
            is_there = g_Page == Page_Settings && g_Host.Left.IsEmpty() && g_Host.Next.IsEmpty() && !IsFading(g_Host);
            return ms < 7500;
        });
        return std::tuple(least, plugin_colors.size(), is_there);
    };
    const auto [least, colors, is_there] = change_pages();
    Check(least == 255 && colors > 4 && is_there, "one page fades into the next one, and the game doesn't show through them");
    const auto [slow_least, slow_colors, is_slow_there] = change_pages(80);
    Check(slow_least == 255 && slow_colors > 4 && is_slow_there, "also if the next one takes long, then the last one stays until it's there");
    g_HasRoom = false;
    const auto [solid, no_colors, is_there_too] = change_pages();
    g_HasRoom = true;
    Check(solid == 255 && no_colors == 2 && is_there_too, "without memory for the last one, they just change");

    // to the settings, and back before they are all there
    first.DrawMs = 0;
    u32 least_solid = 255;
    std::vector<u32> reopened;
    Run({ first, second }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 5500, HidNpadButton_A) | Press(ms, 5580, HidNpadButton_B) |
                                   ((ms >= 6500 && ms < 6540) || (ms >= 6580 && ms < 6620) ? (u64)OpenCombo : 0);
        if (ms > 5400 && ms < 6400)
            least_solid = std::min(least_solid, PixelAt(640, 360) >> 24);
        if (ms > 6500 && ms < 6900)
            reopened.push_back(PixelAt(640, 360) >> 24);
        return ms < 7000;
    });
    Check(least_solid == 255, "going back while it still fades doesn't let the game shine through either");
    int largest_step = 0;
    for (size_t i = 1; i < reopened.size(); i++)
        largest_step = std::max(largest_step, std::abs((int)reopened[i] - (int)reopened[i - 1]));
    Check(!reopened.empty() && reopened.back() == 255 && largest_step > 0 && largest_step < 70, "opening it again while it closes goes on from there");

    // details have other sizes of text, so the font's texture gets larger while they fade out
    u32 least_of_pages = 255;
    std::set<u32> looks[2]; // of a line in the middle, on the way there and back
    Run({ first, second }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 5500, HidNpadButton_Down) | Press(ms, 5700, HidNpadButton_Down) | Press(ms, 6000, HidNpadButton_A) | Press(ms, 6500, HidNpadButton_B);
        if (ms > 5950 && ms < 6900)
        {
            u32 sum = 0;
            for (int x = 420; x < 860; x++)
            {
                least_of_pages = std::min(least_of_pages, PixelAt(x, 360) >> 24);
                sum += PixelAt(x, 360) & 0xFF;
            }
            looks[ms > 6450].insert(sum);
        }
        return ms < 7000;
    });
    Check(least_of_pages == 255 && looks[0].size() > 6 && looks[1].size() > 6, "the list and its pages fade into each other, whatever happens to their textures");

    // a slow console
    std::vector<int> slow_steps = { 0 };
    Run({ first }, [&](u64 ms)
    {
        g_Console.OpenNs = 60000000;
        g_Console.PresentNs = 22000000;
        g_Console.TakeNs = 16666667;
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo);
        if (const int alpha = g_Console.Route ? PixelAt(640, 360) >> 24 : 0; alpha != slow_steps.back())
            slow_steps.push_back(alpha);
        return ms < 6500;
    });
    largest_step = 0;
    for (size_t i = 1; i < slow_steps.size(); i++)
        largest_step = std::max(largest_step, slow_steps[i] - slow_steps[i - 1]);
    Check(slow_steps.size() > 7 && slow_steps.back() == 255 && largest_step < 60, "if opening and drawing take long, it still fades");

    // one that changes all the time, also while it fades. Screen_Present compares each picture
    FakePlugin moving = { "moving", []
    {
        const float x = (float)(g_Console.Ns / 1000000 % 400);
        ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(300, 100), ImVec2(980, 620), IM_COL32(100, 0, 0, 255));
        ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(300 + x, 330), ImVec2(500 + x, 390), IM_COL32(0, 200, 0, 255));
    } };
    moving.GoesBackWithB = true;
    std::set<u32> moving_colors;
    u32 least_moving = 255;
    Run({ moving, second }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 5500, HidNpadButton_A) | Press(ms, 6000, HidNpadButton_B) | Press(ms, 6500, HidNpadButton_B);
        if (ms > 5400 && ms < 6400)
            least_moving = std::min(least_moving, PixelAt(640, 360) >> 24);
        if (ms > 5490 && ms < 5700)
            moving_colors.insert(PixelAt(640, 360));
        return ms < 7000;
    });
    Check(least_moving == 255 && moving_colors.size() > 6 && g_IsUpToDate, "a page can change while it fades");
    const size_t fades = g_Console.Log.find("fades:\n  to the list: first after ");
    Check(g_Console.Log.find(" 0 late", fades) != std::string::npos && g_Console.Log.find(" 1 late", fades) == std::string::npos, "none is late if drawing takes no time");
    Check(fades != std::string::npos && g_Console.Log.find("\n  to moving: first after ", fades) != std::string::npos && g_Console.Log.find("\n  to nothing: first after ", fades) != std::string::npos,
          "the log tells how smooth each fade was");

    // the message that it waits for a plugin is much smaller than the list. here it's replaced again right away
    std::vector<int> last_edges;
    int largest_drop = 0;
    Run({ first, second }, [&](u64 ms)
    {
        Plugin0().DrawMs = ms > 5400 && ms < 6200 ? 530 : 0; // the message is only there for a moment
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 5500, HidNpadButton_A);
        if (ms > 5450)
        {
            std::vector<int> edges;
            for (int y = 110; y < 610; y += 20)
                for (int x = 310; x < 980; x += 20)
                    edges.push_back(PixelAt(x, y) >> 24);
            for (size_t i = 0; i < last_edges.size(); i++)
                largest_drop = std::max(largest_drop, last_edges[i] - edges[i]);
            last_edges = edges;
        }
        return ms < 7000;
    });
    Check(largest_drop > 0 && largest_drop < 70, "what covers most of the screen doesn't disappear at once if a fade is interrupted");

    bool comes_back = false;
    Run({ first }, [&](u64 ms)
    {
        g_Console.In.Buttons = Press(ms, 5000, OpenCombo) | Press(ms, 6200, HidNpadButton_B);
        g_Console.In.Capture = ms >= 6000 && ms < 6080;
        comes_back |= ms > 6300 && g_Console.Route;
        return ms < 7500;
    });
    Check(!comes_back && !g_Console.ScreenOpen, "a menu that is closed during a screenshot doesn't come back");

    u64 hidden_after = 0;
    Run({ first }, [&](u64 ms)
    {
        g_Console.In.Chat = HoldC(ms, 5000);
        g_Console.In.Home = ms >= 5500 && ms < 5600;
        if (ms >= 5500 && hidden_after == 0 && !g_Console.Route)
            hidden_after = ms - 5500;
        return ms < 6000;
    });
    Check(hidden_after > 0 && hidden_after < 40, "home closes the menu without a fade");

    // its picture is gone too
    Run({ first }, [&](u64 ms)
    {
        g_Console.In.Chat = HoldC(ms, 5000) || HoldC(ms, 5700);
        if (!g_Host.Left.IsEmpty())
            Plugin0().Stops = true;
        return ms < 6500;
    });
    Check(!g_Console.ScreenOpen && !g_Console.Blocked, "a plugin can stop while its menu fades out");

    // the one below follows
    std::vector<int> tops;
    bool was_sent = false;
    Run({}, [&](u64 ms)
    {
        if (ms >= 5000 && !std::exchange(was_sent, true))
        {
            SendNotification({ .DurationMs = 1000, .Title = "first" });
            SendNotification({ .DurationMs = 2000, .Title = "second" });
        }
        if (ms > 5750 && ms < 6500 && g_Console.Route)
        {
            // from below, the bottom edge of the last one
            int y = 200;
            while (y > 0 && PixelAt(640, y) >> 24 < 255)
                y--;
            if (tops.empty() || tops.back() != y)
                tops.push_back(y);
        }
        return ms < 9000;
    });
    Check(tops.size() > 4 && std::is_sorted(tops.rbegin(), tops.rend()) && tops.front() - tops.back() > 40, "when a notification leaves, the next one moves to its place");
}

int main()
{
    TestOpenAndClose();
    TestFades();
    TestGivingInputBack();
    TestSystem();
    TestTheme();
    TestThemeSettings();
    TestHud();
    TestEmptyHud();
    TestChatButton();
    TestIdle();
    TestHoldSetting();
    TestFirstMenu();
    TestSeveralPlugins();
    TestClosingPlugin();
    TestGoingBack();
    TestList();
    TestUpdates();
    TestRefusedPlugins();
    TestDetails();
    TestLog();
    TestWindowPosition();
    TestTouchingList();
    TestBrokenPlugins();
    TestImages();
    TestTiming();
    TestNotifications();
    TestKaihen();
    Check(g_IsUpToDate, "every picture had all changes");
    Check(g_HasStack, "and was drawn with a stack that is large enough for imgui");
    return CheckResult();
}
