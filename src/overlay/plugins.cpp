#include "plugins.h"
#include "../plugin/log.h"
#include "session.h"
#include <atomic>
#include <string.h>

// what hen sends, see kaihen/protocol.h. older versions of it don't have all of them
enum : u32
{
    HenCommand_CreateSession,
    HenCommand_RequestExit,
    HenCommand_Application,
};

static constexpr Result BadInput = MAKERESULT(Module_Libnx, LibnxError_BadInput);

static constexpr size_t ControlStackSize = 0x4000;
static constexpr int ControlPriority = 0x2C;

Plugin g_Plugins[MaxPlugins];

// hen does nothing else until it has its answer, and the main thread can wait for services that
// wait for hen. so a thread that never waits for anything else answers
static Thread            g_ControlThread;
static Handle            g_Control;
static std::atomic<bool> g_ControlStopped, g_ExitRequested;
static Mutex             g_NewSessionsLock;
static Handle            g_NewSessions[MaxPlugins]; // for the main thread
static bool              g_Changed;

static struct
{
    char        Name[sizeof(LinkConnect::Name)];
    const char* Error;
} g_LoggedErrors[MaxPlugins];
static int g_LoggedErrorCount;

static void CloseMemory(TransferMemory* memory)
{
    if (memory->map_addr != nullptr)
        (void)tmemUnmap(memory);
    if (memory->handle != INVALID_HANDLE)
        svcCloseHandle(memory->handle);
    *memory = {};
}

static void Remove(Plugin& plugin)
{
    g_Changed |= plugin.IsShown();
    CloseMemory(&plugin.Shared);
    svcCloseHandle(plugin.Session);
    plugin.Picture.Clear();
    plugin = {};
}

static Result CreateSession(Handle* out_client)
{
    Result rc = MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    mutexLock(&g_NewSessionsLock);
    for (Handle& session : g_NewSessions)
        if (session == INVALID_HANDLE)
        {
            Handle server, client;
            rc = svcCreateSession(&server, &client, false, 0);
            if (R_SUCCEEDED(rc))
            {
                session = server;
                *out_client = client;
            }
            break;
        }
    mutexUnlock(&g_NewSessionsLock);
    return rc;
}

static void HandleControl(const Message& message)
{
    Handle client = INVALID_HANDLE;
    Result rc = BadInput;
    switch (message.Command)
    {
    case HenCommand_CreateSession: rc = CreateSession(&client); break;
    case HenCommand_RequestExit:   rc = 0; g_ExitRequested = true; break;
    case HenCommand_Application:   rc = 0; break; // a game started or ended
    }
    (void)Session_Reply(g_Control, rc, nullptr, 0, client);
    if (client != INVALID_HANDLE)
        svcCloseHandle(client);
}

static void ControlThread(void*)
{
    // fails when hen is gone, or in Plugins_Exit
    Message message;
    int index;
    while (!g_ControlStopped && R_SUCCEEDED(Session_Receive(&g_Control, 1, UINT64_MAX, &index, &message)))
    {
        if (message.Type == MessageType_Close)
            break;
        if (message.Type == MessageType_Request)
            HandleControl(message);
        if (message.Attached != INVALID_HANDLE)
            svcCloseHandle(message.Attached);
    }
}

Result Plugins_Init(Handle control)
{
    g_Control = control;
    g_ControlStopped = g_ExitRequested = false;
    g_Changed = false;
    g_LoggedErrorCount = 0;
    mutexInit(&g_NewSessionsLock);
    Result rc = threadCreate(&g_ControlThread, ControlThread, nullptr, nullptr, ControlStackSize, ControlPriority, -2);
    if (R_FAILED(rc))
        return rc;
    rc = threadStart(&g_ControlThread);
    if (R_FAILED(rc))
        threadClose(&g_ControlThread);
    return rc;
}

static void AddNewSessions()
{
    mutexLock(&g_NewSessionsLock);
    for (Handle& session : g_NewSessions)
    {
        if (session == INVALID_HANDLE)
            continue;
        for (Plugin& plugin : g_Plugins)
            if (plugin.Session == INVALID_HANDLE)
            {
                plugin.Session = session;
                session = INVALID_HANDLE;
                break;
            }
        // there are too many, so it has to try again later
        if (session != INVALID_HANDLE)
            svcCloseHandle(session);
        session = INVALID_HANDLE;
    }
    mutexUnlock(&g_NewSessionsLock);
}

void Plugins_Exit()
{
    g_ControlStopped = true;
    svcCancelSynchronization(g_ControlThread.handle);
    threadWaitForExit(&g_ControlThread);
    threadClose(&g_ControlThread);
    AddNewSessions();
    for (Plugin& plugin : g_Plugins)
        if (plugin.Session != INVALID_HANDLE)
            Remove(plugin);
}

static Result OpenMemory(Plugin& plugin, Message& message, size_t size)
{
    CloseMemory(&plugin.Shared);
    tmemLoadRemote(&plugin.Shared, message.Attached, size, Perm_Rw);
    message.Attached = INVALID_HANDLE;
    return tmemMap(&plugin.Shared);
}

static Result Connect(Plugin& plugin, Message& message)
{
    LinkConnect info;
    if (message.Size < sizeof(info) || message.Attached == INVALID_HANDLE || plugin.IsConnected())
        return BadInput;
    memcpy(&info, message.Data, sizeof(info));
    if (info.Version != LinkVersion && info.Version != LinkVersion_FixedMemory)
        return LinkResult_WrongVersion;
    if (const Result rc = OpenMemory(plugin, message, info.Version == LinkVersion ? LinkFirstMemorySize : LinkMaxMemorySize); R_FAILED(rc))
        return rc;
    info.Name[sizeof(info.Name) - 1] = 0;
    plugin.Info = info;
    return 0;
}

static Result SetMemory(Plugin& plugin, Message& message)
{
    LinkMemory memory;
    if (message.Size < sizeof(memory) || message.Attached == INVALID_HANDLE || !plugin.IsConnected())
        return BadInput;
    memcpy(&memory, message.Data, sizeof(memory));
    if (memory.Size > LinkMaxMemorySize)
        return BadInput;
    return OpenMemory(plugin, message, memory.Size);
}

// returns what is wrong, or null
static const char* HandleDone(Plugin& plugin, const Message& message)
{
    LinkDone done;
    if (message.Size < sizeof(done) || !plugin.IsConnected() || plugin.State == PluginState_Waiting)
        return "it sent a wrong message";
    memcpy(&done, message.Data, sizeof(done));
    const bool has_drawn = plugin.State == PluginState_Drawing;
    plugin.State = PluginState_Waiting;
    plugin.HudShown = done.HudShown;
    plugin.Problem = has_drawn && plugin.Info.Version == LinkVersion ? done.Problem : LinkProblem_None;
    if (!has_drawn)
        return nullptr;
    static constexpr PictureHeader nothing = {};
    if (done.PictureSize > plugin.Shared.size)
        return "its picture is too large";
    const char* error = done.PictureSize != 0 ? plugin.Picture.Read(plugin.Shared.map_addr, done.PictureSize) : plugin.Picture.Read(&nothing, sizeof(nothing));
    // it can be too late for what it was asked. its textures still count, they are only sent once
    plugin.HasPicture = error == nullptr && plugin.Asked == plugin.Wanted && plugin.Problem == LinkProblem_None;
    g_Changed = true;
    return error;
}

// it connects again and can do the same over and over, so each error is only logged once
static void LogError(const Plugin& plugin, const char* error)
{
    for (int i = 0; i < g_LoggedErrorCount; i++)
        if (g_LoggedErrors[i].Error == error && strcmp(g_LoggedErrors[i].Name, plugin.Info.Name) == 0)
            return;
    if (g_LoggedErrorCount == MaxPlugins)
        return;
    auto& logged = g_LoggedErrors[g_LoggedErrorCount++];
    strcpy(logged.Name, plugin.Info.Name);
    logged.Error = error;
    Overlay_Log("disconnected %s, %s", plugin.Info.Name, error);
}

static void HandlePlugin(Plugin& plugin, Message& message)
{
    if (message.Command == LinkCommand_NextRequest)
    {
        // the reply is sent once a new picture is needed
        if (const char* error = HandleDone(plugin, message))
        {
            LogError(plugin, error);
            Remove(plugin);
        }
        return;
    }
    Result rc = BadInput;
    if (message.Command == LinkCommand_Connect)
        rc = Connect(plugin, message);
    else if (message.Command == LinkCommand_SetMemory)
        rc = SetMemory(plugin, message);
    if (R_FAILED(Session_Reply(plugin.Session, rc, nullptr, 0, INVALID_HANDLE)) || R_FAILED(rc))
        Remove(plugin);
}

void Plugins_Wait(u64 timeout_ns)
{
    AddNewSessions();
    Handle sessions[MaxPlugins];
    Plugin* plugins[MaxPlugins];
    int count = 0;
    for (Plugin& plugin : g_Plugins)
        if (plugin.Session != INVALID_HANDLE)
        {
            plugins[count] = &plugin;
            sessions[count++] = plugin.Session;
        }

    if (count == 0)
    {
        svcSleepThread(timeout_ns);
        return;
    }
    Message message;
    int index = -1;
    const Result rc = Session_Receive(sessions, count, timeout_ns, &index, &message);
    if (index < 0 || index >= count)
    {
        // without this, an error would keep the cpu busy
        if (R_FAILED(rc) && rc != KERNELRESULT(TimedOut))
            svcSleepThread(timeout_ns);
        return;
    }
    if (R_FAILED(rc) || message.Type == MessageType_Close)
    {
        Remove(*plugins[index]);
        return;
    }
    if (message.Type == MessageType_Request)
        HandlePlugin(*plugins[index], message);
    if (message.Attached != INVALID_HANDLE)
        svcCloseHandle(message.Attached);
}

void Plugins_Ask(Plugin& plugin, const DrawRequest& request)
{
    plugin.State = PluginState_Drawing;
    plugin.Asked = { request.Menu, request.Hud };
    if (R_FAILED(Session_Reply(plugin.Session, 0, &request, sizeof(request), INVALID_HANDLE)))
        Remove(plugin);
}

bool Plugins_AreDrawing()
{
    for (const Plugin& plugin : g_Plugins)
        if (plugin.State == PluginState_Drawing && !plugin.Wanted.IsEmpty())
            return true;
    return false;
}

bool Plugins_TakeChanges()
{
    const bool changed = g_Changed;
    g_Changed = false;
    return changed;
}

bool Plugins_IsExitRequested() { return g_ExitRequested; }
