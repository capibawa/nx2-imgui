#include "plugins.h"
#include "../plugin/control.h"
#include "../plugin/log.h"
#include "notifications.h"
#include <algorithm>
#include <initializer_list>
#include <string.h>
#include <utility>
#include <vector>

static constexpr Result BadInput = MAKERESULT(Module_Libnx, LibnxError_BadInput);

Plugin g_Plugins[MaxPlugins];
RefusedPlugin g_RefusedPlugins[MaxPlugins];

// from the thread that answers hen, for the main thread
struct NewSession
{
    Handle  Session;
    Message First;
};
static Mutex                   g_NewSessionsLock;
static std::vector<NewSession> g_NewSessions;

static bool g_Changed;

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

static Result OpenMemory(Plugin& plugin, Message& message, size_t size)
{
    CloseMemory(&plugin.Shared);
    tmemLoadRemote(&plugin.Shared, message.Attached, size, Perm_Rw);
    message.Attached = INVALID_HANDLE;
    return tmemMap(&plugin.Shared);
}

// older plugins don't have the last fields. older_sizes are without them, the smallest first
template<typename T> static bool ReadOlder(const Message& message, std::initializer_list<size_t> older_sizes, T* out)
{
    *out = {};
    size_t size = 0;
    for (const size_t older : older_sizes)
        if (message.Size >= older)
            size = older;
    if (message.Size >= sizeof(T))
        size = sizeof(T);
    memcpy(out, message.Data, size);
    return size != 0;
}

template<size_t Size> static void EndText(char (&text)[Size]) { text[Size - 1] = 0; }

// for the menu
static void RememberRefused(const LinkConnect& info)
{
    RefusedPlugin* const end = g_RefusedPlugins + MaxPlugins;
    RefusedPlugin* slot = std::find_if(g_RefusedPlugins, end, [&](const RefusedPlugin& p) { return strcmp(p.Info.Name, info.Name) == 0; });
    if (slot == end)
        slot = std::find_if(g_RefusedPlugins, end, [](const RefusedPlugin& p) { return !p.IsRunning(); });
    if (slot != end)
        *slot = { info, NowMs() };
}

static Result Connect(Plugin& plugin, Message& message)
{
    LinkConnect info;
    if (!ReadOlder(message, { offsetof(LinkConnect, Title), offsetof(LinkConnect, PluginVersion) }, &info) || plugin.IsConnected())
        return BadInput;
    EndText(info.Name);
    EndText(info.Title);
    EndText(info.PluginVersion);
    EndText(info.Author);
    EndText(info.Repository);
    if (info.Version > LinkVersion)
        RememberRefused(info);
    if (info.Version < LinkVersion_FixedMemory || info.Version > LinkVersion)
        return LinkResult_WrongVersion;
    if (message.Attached == INVALID_HANDLE)
        return BadInput;
    if (const Result rc = OpenMemory(plugin, message, info.Version == LinkVersion_FixedMemory ? LinkMaxMemorySize : LinkFirstMemorySize); R_FAILED(rc))
        return rc;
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
    if (!ReadOlder(message, { offsetof(LinkDone, Summary), offsetof(LinkDone, Dot) }, &done) || !plugin.IsConnected() || plugin.State == PluginState_Waiting)
        return "it sent an invalid message";
    EndText(done.Summary);
    if (plugin.Describes)
    {
        strcpy(plugin.Summary, done.Summary);
        plugin.Dot = done.Dot;
    }
    const bool has_drawn = plugin.State == PluginState_Drawing;
    plugin.State = PluginState_Waiting;
    plugin.HudShown = done.HudShown;
    plugin.Asks120Hz = done.Asks120Hz;
    plugin.Problem = has_drawn && plugin.Info.Version != LinkVersion_FixedMemory ? done.Problem : LinkProblem_None;
    if (!has_drawn)
        return nullptr;
    if (done.HasMoreImages)
        plugin.DrawAt = 0;
    static constexpr PictureHeader nothing = {};
    if (done.PictureSize > plugin.Shared.size)
        return "its picture is too large";
    const void* picture = done.PictureSize != 0 ? plugin.Shared.map_addr : &nothing;
    const size_t size = done.PictureSize != 0 ? done.PictureSize : sizeof(nothing);
    // mostly nothing changed, and comparing the triangles takes much longer
    if (plugin.HasPicture && plugin.Problem == LinkProblem_None && plugin.Picture.IsSame(picture, size))
        return nullptr;
    const char* error = plugin.Picture.Read(picture, size);
    // it can be too late for what it was asked. its textures still count, they are only sent once
    plugin.HasPicture = error == nullptr && plugin.Asked == plugin.Wanted && plugin.Problem == LinkProblem_None;
    g_Changed = true;
    return error;
}

// it connects again and can do the same over and over, so each error is only logged once
static void LogError(const Plugin& plugin, const char* what, const char* error)
{
    for (int i = 0; i < g_LoggedErrorCount; i++)
        if (g_LoggedErrors[i].Error == error && strcmp(g_LoggedErrors[i].Name, plugin.Info.Name) == 0)
            return;
    if (g_LoggedErrorCount == MaxPlugins)
        return;
    auto& logged = g_LoggedErrors[g_LoggedErrorCount++];
    strcpy(logged.Name, plugin.Info.Name);
    logged.Error = error;
    Overlay_Log("%s %s, %s", what, plugin.Info.Name, error);
}

static void HandlePlugin(Plugin& plugin, Message& message)
{
    if (message.Command == LinkCommand_NextRequest)
    {
        // the reply is sent once a new picture is needed
        if (const char* error = HandleDone(plugin, message))
        {
            LogError(plugin, "disconnected", error);
            Remove(plugin);
        }
        else if (plugin.Picture.MissesImage())
            LogError(plugin, "can't show an image of", "there's no memory left for it");
        return;
    }
    Result rc = BadInput;
    if (message.Command == LinkCommand_Connect)
        rc = Connect(plugin, message);
    else if (message.Command == LinkCommand_SetMemory)
        rc = SetMemory(plugin, message);
    else if (message.Command == LinkCommand_CloseMenu || message.Command == LinkCommand_GoBack)
    {
        // not if the menu was closed or opened again since the plugin was asked
        if (plugin.Wanted.Menu && !plugin.Opened)
            plugin.Leave = message.Command == LinkCommand_GoBack ? MenuLeave_Back : MenuLeave_Close;
        rc = 0;
    }
    if (R_FAILED(Session_Reply(plugin.Session, rc, nullptr, 0, INVALID_HANDLE)) || R_FAILED(rc))
        Remove(plugin);
}

static void CloseAttached(const Message& message)
{
    if (message.Attached != INVALID_HANDLE)
        svcCloseHandle(message.Attached);
}

static Result AddNotification(const Message& message)
{
    LinkNotification notification;
    if (!ReadOlder(message, {}, &notification))
        return BadInput;
    EndText(notification.Title);
    EndText(notification.Text);
    return notification.Title[0] != 0 ? Notifications_Add(notification) : BadInput;
}

// on the thread that answers hen. notifications are answered right here, as a game can wait for that. the main thread only
// looks for new sessions between two pictures
static void HandleFirstMessage(Handle session, const Message& message)
{
    if (message.Command == LinkCommand_Notify)
    {
        (void)Session_Reply(session, AddNotification(message), nullptr, 0, INVALID_HANDLE);
        CloseAttached(message);
        svcCloseHandle(session);
        return;
    }
    mutexLock(&g_NewSessionsLock);
    g_NewSessions.push_back({ session, message });
    mutexUnlock(&g_NewSessionsLock);
}

Result Plugins_Init(Handle control)
{
    g_Changed = false;
    g_LoggedErrorCount = 0;
    std::fill_n(g_RefusedPlugins, MaxPlugins, RefusedPlugin{});
    return Control_Start(control, HandleFirstMessage);
}

static void AddNewSessions()
{
    mutexLock(&g_NewSessionsLock);
    std::vector<NewSession> added = std::exchange(g_NewSessions, {});
    mutexUnlock(&g_NewSessionsLock);
    for (NewSession& session : added)
    {
        Plugin* const slot = std::find_if(g_Plugins, g_Plugins + MaxPlugins, [](const Plugin& plugin) { return plugin.Session == INVALID_HANDLE; });
        if (slot != g_Plugins + MaxPlugins)
        {
            slot->Session = session.Session;
            HandlePlugin(*slot, session.First);
        }
        else // there are too many, so it has to try again later
            svcCloseHandle(session.Session);
        CloseAttached(session.First);
    }
}

void Plugins_Exit()
{
    Control_Stop();
    AddNewSessions();
    for (Plugin& plugin : g_Plugins)
        if (plugin.Session != INVALID_HANDLE)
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
    CloseAttached(message);
}

void Plugins_Ask(Plugin& plugin, const DrawRequest& request)
{
    plugin.State = PluginState_Drawing;
    plugin.Asked = { request.Menu, request.Hud };
    plugin.Describes = request.Describe;
    LinkOldRequest old = { .Status = request.Status, .Menu = request.Menu, .Hud = request.Hud, .Opened = request.Opened };
    memcpy(old.Input, &request.Input, sizeof(old.Input));
    const bool is_old = plugin.Info.Version <= LinkVersion_NoMouse;
    if (R_FAILED(Session_Reply(plugin.Session, 0, is_old ? (const void*)&old : &request, is_old ? sizeof(old) : sizeof(request), INVALID_HANDLE)))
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
