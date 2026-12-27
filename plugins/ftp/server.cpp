// the server's thread, its settings, and the threads of the clients
#include "server.h"
#include "clock.h"
#include "files.h"
#include "nx2-imgui/overlay.h"
#include "session.h"
#include <algorithm>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static constexpr int    Priority = 0x2C; // the same as the menu
static constexpr size_t StackSize = 0x8000;
static constexpr int    WaitMs = 250;
static constexpr u64    RetryMs = 1000, AddressMs = 2000;
static constexpr int    MaxFailures = 3; // of the listener in a row
static constexpr int    MaxEmpty = 3; // times that nobody was there after all
static constexpr u32    FirstSocketBuffer = 0x10000, MaxSocketBuffer = 0x40000;

struct Client : Connection
{
    Thread                Runner;
    bool                  IsUsed; // needs the lock
    std::atomic<bool>     HasExited;
    const ServerSettings* Settings;
};

struct Problem
{
    ServerError Error;
    u32         Code;
};

static Thread      g_Thread;
static SharedState g_Shared;
static Client      g_Clients[MaxServerClients]; // only the server's thread starts and ends them

static Mutex   g_Lock;
static CondVar g_HasChanged, g_HasEnded;
// these need the lock
static ServerSettings   g_Settings;
static bool             g_IsWanted;
static std::atomic<u32> g_Version; // counts up when the clients have to end. can be read without the lock
static bool             g_IsRunning; // or some clients still are
static ServerState      g_State;
static Problem          g_Problem;
static std::string      g_Address;

// ---- clients

static void RunClient(void* arg)
{
    Client& client = *(Client*)arg;
    Session_Run(client, *client.Settings, g_Shared);
    close(client.Socket);
    client.HasExited = true;
}

static Result StartThread(Thread* thread, ThreadFunc run, void* arg)
{
    Result rc = threadCreate(thread, run, arg, nullptr, StackSize, Priority, -2);
    if (R_FAILED(rc))
        return rc;
    rc = threadStart(thread);
    if (R_FAILED(rc))
        threadClose(thread);
    return rc;
}

// makes room for others
static void RemoveClients(bool waits)
{
    for (Client& client : g_Clients)
    {
        if (!client.IsUsed || (!waits && !client.HasExited))
            continue;
        threadWaitForExit(&client.Runner);
        threadClose(&client.Runner);
        g_Shared.ClientCount--;
        mutexLock(&g_Lock);
        client.IsUsed = false;
        mutexUnlock(&g_Lock);
    }
}

static void EndClients()
{
    for (Client& client : g_Clients)
        client.IsEnded = true;
}

static std::string GetAddressText(u32 address)
{
    const in_addr in = { address };
    char text[INET_ADDRSTRLEN];
    return inet_ntop(AF_INET, &in, text, sizeof(text));
}

static bool AddClient(int socket, u32 address, const ServerSettings& settings)
{
    static u32 last_id;
    RemoveClients(false);
    Client* const client = std::find_if(std::begin(g_Clients), std::end(g_Clients), [](const Client& c) { return !c.IsUsed; });
    if (client == std::end(g_Clients))
        return false;
    client->HasExited = false;
    client->Settings = &settings;
    client->Socket = socket;
    client->Address = address;
    client->IsEnded = false;
    g_Shared.ClientCount++;
    mutexLock(&g_Lock);
    client->Shown = {};
    client->Shown.Id = ++last_id;
    client->Shown.Address = GetAddressText(address);
    client->IsUsed = true;
    mutexUnlock(&g_Lock);
    const Result rc = StartThread(&client->Runner, RunClient, client);
    if (R_SUCCEEDED(rc))
        return true;
    Overlay_Log("can't start a thread for a client: 0x%x", rc);
    g_Shared.ClientCount--;
    mutexLock(&g_Lock);
    client->IsUsed = false;
    mutexUnlock(&g_Lock);
    return false;
}

// ---- the console

static Result OpenSockets()
{
    // each thread that waits in a call needs a session. the later ones are slower, but use less
    static constexpr struct { u32 Sessions, BufferSize; } wanted[] =
    {
        { MaxServerClients + 1, MaxSocketBuffer }, { MaxServerClients / 2, MaxSocketBuffer }, { MaxServerClients / 2, FirstSocketBuffer }, { 2, FirstSocketBuffer }
    };
    Result rc = 0;
    for (const auto& [sessions, size] : wanted)
    {
        SocketInitConfig config = {};
        config.tcp_tx_buf_size = config.tcp_rx_buf_size = FirstSocketBuffer;
        config.tcp_tx_buf_max_size = config.tcp_rx_buf_max_size = size;
        config.sb_efficiency = 4; // enough for four connections with the largest buffers
        config.num_bsd_sessions = sessions;
        config.bsd_service_type = BsdServiceType_Auto;
        rc = socketInitialize(&config);
        if (R_FAILED(rc))
            continue;
        g_Shared.MaxSocketBuffer = size;
        if (sessions != wanted[0].Sessions)
            Overlay_Log("the network is slower, it only gets %u sessions and buffers of %u KB", sessions, size / 1024);
        break;
    }
    return rc;
}

static Problem OpenCard(const std::string& folder)
{
    if (!Overlay_OpenSdCard() || (g_SdCard == nullptr && (g_SdCard = fsdevGetDeviceFileSystem("sdmc")) == nullptr))
        return { ServerError_SdCard, fsdevGetLastResult() };
    Path path;
    FsDirEntryType type = FsDirEntryType_Dir;
    const Result rc = MakePath("/", "/", folder, &path) ? GetType(path, &type) : FsNotFound;
    if (R_FAILED(rc) || type != FsDirEntryType_Dir)
        return { ServerError_NoFolder, R_FAILED(rc) ? rc : FsNotFound };
    return {};
}

static void OpenTime()
{
    static bool was_opened;
    if (was_opened)
        return;
    was_opened = true;
    if (const Result rc = timeInitialize(); R_FAILED(rc))
        Overlay_Log("can't use the clock, lists have no times: 0x%x", rc);
}

static Problem Listen(int port, int* out)
{
    const int listener = socket(AF_INET, SOCK_STREAM, 0), yes = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    // a connection can be gone before accept, that must not wait for the next one then
    fcntl(listener, F_SETFL, O_NONBLOCK);
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    if (bind(listener, (sockaddr*)&address, sizeof(address)) == 0 && listen(listener, MaxServerClients) == 0)
    {
        *out = listener;
        return {};
    }
    const int error = errno;
    if (listener >= 0)
        close(listener);
    return { error == EADDRINUSE || error == EACCES ? ServerError_Port : ServerError_Network, (u32)error };
}

// ---- the thread

static bool IsCurrent(u32 version) { return g_Version == version; }

static void SetState(u32 version, ServerState state, const Problem& problem)
{
    static Problem last;
    if (problem.Error != ServerError_None && (problem.Error != last.Error || problem.Code != last.Code))
    {
        static constexpr const char* what[] = { "", "open the sd card", "use the network", "use the port", "find the folder" };
        Overlay_Log("can't %s: 0x%x", what[problem.Error], problem.Code);
    }
    last = problem;
    mutexLock(&g_Lock);
    // or it would replace what a newer call has set
    if (IsCurrent(version))
    {
        g_State = state;
        g_Problem = problem;
    }
    mutexUnlock(&g_Lock);
}

static void UpdateAddress(u32 version)
{
    static u32 last;
    u32 address = gethostid();
    if (address == INADDR_LOOPBACK || address == htonl(INADDR_LOOPBACK))
        address = 0;
    if (address != 0)
    {
        // nobody can use the connections of another network anymore
        if (address != last)
            EndClients();
        last = address;
    }
    mutexLock(&g_Lock);
    if (IsCurrent(version))
        g_Address = address != 0 ? GetAddressText(address) : "";
    mutexUnlock(&g_Lock);
}

// until the settings change, or the listener breaks
static void AcceptClients(int listener, const ServerSettings& settings, u32 version, int* failures)
{
    u64 address_at = NowMs();
    UpdateAddress(version);
    SetState(version, ServerState_On, {});
    int empty = 0;
    while (IsCurrent(version))
    {
        if (NowMs() >= address_at + AddressMs)
        {
            address_at = NowMs();
            UpdateAddress(version);
        }
        pollfd wait = { listener, POLLIN, 0 };
        const int count = poll(&wait, 1, WaitMs);
        if (count < 0)
            return;
        if (count > 0)
        {
            sockaddr_in from = {};
            socklen_t size = sizeof(from);
            const int socket = accept(listener, (sockaddr*)&from, &size);
            // the client can be gone already. a broken listener has nobody each time
            if (socket < 0 && (errno == ECONNABORTED || (errno == EAGAIN && ++empty < MaxEmpty)))
                continue;
            if (socket < 0)
                return;
            fcntl(socket, F_SETFL, 0); // it can be taken over from the listener
            if (!AddClient(socket, from.sin_addr.s_addr, settings))
            {
                static constexpr char reply[] = "421 All connections are in use\r\n";
                send(socket, reply, strlen(reply), 0);
                close(socket);
            }
        }
        *failures = empty = 0;
        RemoveClients(false);
    }
}

static void WaitForChange(u32 version, u64 ms)
{
    const u64 end = NowNs() + ms * 1000000;
    mutexLock(&g_Lock);
    for (u64 now; IsCurrent(version) && (now = NowNs()) < end;)
        condvarWaitTimeout(&g_HasChanged, &g_Lock, end - now);
    mutexUnlock(&g_Lock);
}

// with the same settings, until they change
static void Run(const ServerSettings& settings, u32 version)
{
    static bool has_sockets; // they stay when it's turned off, nobody else could use their memory
    int failures = 0;
    while (IsCurrent(version))
    {
        Problem problem = OpenCard(settings.Folder);
        if (problem.Error == ServerError_None)
        {
            OpenTime();
            if (!has_sockets)
            {
                const Result rc = OpenSockets();
                has_sockets = R_SUCCEEDED(rc);
                if (!has_sockets)
                    problem = { ServerError_Network, rc };
            }
        }
        int listener = -1;
        if (problem.Error == ServerError_None)
            problem = Listen(settings.Port, &listener);
        if (problem.Error == ServerError_None)
        {
            AcceptClients(listener, settings, version, &failures);
            close(listener);
        }
        else
            SetState(version, ServerState_Starting, problem);
        if (!IsCurrent(version))
            break;
        // when the console sleeps only the listener may break, clients can go on then
        failures++;
        RemoveClients(false);
        if (has_sockets && (failures >= MaxFailures || (problem.Error == ServerError_Network && g_Shared.ClientCount == 0)))
        {
            EndClients();
            RemoveClients(true);
            socketExit();
            has_sockets = false;
            failures = 0;
        }
        WaitForChange(version, RetryMs);
    }
    EndClients();
    RemoveClients(true);
}

static void RunServer(void*)
{
    mutexLock(&g_Lock);
    while (true)
    {
        g_IsRunning = g_IsWanted;
        if (!g_IsWanted)
        {
            condvarWakeAll(&g_HasEnded);
            condvarWait(&g_HasChanged, &g_Lock);
            continue;
        }
        const ServerSettings settings = g_Settings;
        const u32 version = g_Version;
        mutexUnlock(&g_Lock);
        Run(settings, version);
        mutexLock(&g_Lock);
    }
}

// ---- for the menu

Result Server_Start()
{
    mutexInit(&g_Lock);
    condvarInit(&g_HasChanged);
    condvarInit(&g_HasEnded);
    for (Client& client : g_Clients)
        mutexInit(&client.Lock);
    return StartThread(&g_Thread, RunServer, nullptr);
}

// with the lock
static void Set(const ServerSettings& settings, bool is_on)
{
    // sessions ask for these each time
    g_Shared.IsReadOnly = settings.IsReadOnly;
    g_Shared.IdleMinutes = settings.IdleMinutes;
    ServerSettings same = settings;
    same.IsReadOnly = g_Settings.IsReadOnly;
    same.IdleMinutes = g_Settings.IdleMinutes;
    const bool is_other = is_on != g_IsWanted || (is_on && !(same == g_Settings));
    g_Settings = settings;
    g_IsWanted = is_on;
    if (is_other)
    {
        g_Version++;
        g_State = is_on ? ServerState_Starting : ServerState_Off;
        g_Problem = {};
        g_Address.clear();
        condvarWakeAll(&g_HasChanged);
    }
}

void Server_Set(const ServerSettings& settings, bool is_on)
{
    mutexLock(&g_Lock);
    Set(settings, is_on);
    mutexUnlock(&g_Lock);
}

void Server_Stop()
{
    mutexLock(&g_Lock);
    Set(g_Settings, false);
    while (g_IsRunning)
        condvarWait(&g_HasEnded, &g_Lock);
    mutexUnlock(&g_Lock);
}

ServerStatus Server_GetStatus()
{
    mutexLock(&g_Lock);
    ServerStatus status = { g_State, g_Problem.Error, g_Problem.Code, g_Address, {} };
    for (Client& client : g_Clients)
        if (g_State != ServerState_Off && client.IsUsed && !client.HasExited)
        {
            mutexLock(&client.Lock);
            status.Clients.push_back(client.Shown);
            mutexUnlock(&client.Lock);
        }
    mutexUnlock(&g_Lock);
    return status;
}

void Server_Disconnect(u32 id)
{
    mutexLock(&g_Lock);
    for (Client& client : g_Clients)
        if (client.IsUsed && client.Shown.Id == id)
            client.IsEnded = true;
    mutexUnlock(&g_Lock);
}
