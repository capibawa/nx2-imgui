// based on https://github.com/NerdsMcGee/kaihen-ftpd-plugin, see licenses.txt

#include "server.h"
#include "clock.h"
#include "heap.h"
#include "nx2-imgui/overlay.h"
#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
#include <ctype.h>
#include <errno.h>
#include <malloc.h>
#include <memory>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <new>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <utility>

static constexpr int    Priority = 0x2C; // the same as the menu
static constexpr size_t StackSize = 0x8000, WorkerStackSize = 0x4000;

// nothing waits longer than this at once. closing a socket may not wake up the thread that waits for it
static constexpr int WaitMs = 250;
static constexpr u64 RetryMs = 1000, AddressMs = 2000;
static constexpr u64 LoginMs = 60000, WrongLoginMs = 1000;
static constexpr u64 ConnectMs = 30000, StalledMs = 60000, DiscardMs = 2000;
static constexpr int MaxWrongLogins = 3;
static constexpr int MaxFailures = 3; // of the listener, then all sockets are opened again

// with less, wifi isn't the limit anymore
static constexpr u32    SocketBufferSize = 0x40000, SmallSocketBufferSize = 0x10000;
static constexpr int    ChunkCount = 2;
static constexpr size_t MaxChunkSize = 0x80000;
static constexpr size_t FreeSize = 0x80000; // stays for the menu, which can't go on without memory
// with more clients each one gets less of both, or the memory of the sockets and of the plugin isn't enough for all of them
static constexpr int    MaxFastClients = 4;
static constexpr size_t ListSize = 0x8000, LineSize = 1024;

enum ClientState
{
    ClientState_Free,
    ClientState_Running,
    ClientState_Done, // its thread has to be closed
};

struct Client
{
    Thread                   Handle;
    std::atomic<ClientState> State;
    std::atomic<bool>        IsEnding; // was asked to
    int                      Socket;
    in_addr_t                Address;
    ServerSettings           Settings; // when it connected
    u32                      Id;
    std::string              File;     // needs the lock
    std::atomic<bool>        IsUpload;
    std::atomic<u64>         Moved, Size, Speed;
};

static Thread  g_Thread;
static Mutex   g_Lock;
static CondVar g_WasSet, g_WasTurnedOff;
// these need the lock
static ServerSettings g_Settings;
static bool           g_IsOn;
static ServerState    g_State;
static ServerError    g_Error;
static u32            g_Code;
static u32            g_Address;

static Client            g_Clients[MaxServerClients];

static int CountClients()
{
    return std::count_if(g_Clients, g_Clients + MaxServerClients, [](const Client& client) { return client.State != ClientState_Free; });
}

// clients read these often, so without the lock
static std::atomic<bool> g_IsReadOnly;
static std::atomic<int>  g_IdleMinutes;

// clients with the old ones have to go
static bool NeedsRestart(const ServerSettings& a, const ServerSettings& b)
{
    return a.Port != b.Port || a.NeedsLogin != b.NeedsLogin || a.User != b.User || a.Password != b.Password || a.Folder != b.Folder;
}

static void Close(int& socket)
{
    if (socket >= 0)
        close(socket);
    socket = -1;
}

static bool IsTimeout(int error) { return error == EAGAIN || error == EWOULDBLOCK; }

static std::string GetAddressText(in_addr_t address)
{
    char text[INET_ADDRSTRLEN];
    const in_addr in = { address };
    return inet_ntop(AF_INET, &in, text, sizeof(text)) != nullptr ? text : "";
}

// ---- files

// fs always reads all of it, a shorter text would give it what is behind
struct FsPath { char Text[FS_MAX_PATH] = {}; };

static FsFileSystem* g_Sd;

static constexpr u32 FsModule = 2;
static bool IsFsError(Result rc, u32 first, u32 last) { return (rc & 0x1FF) == FsModule && (rc >> 9) >= first && (rc >> 9) <= last; }
static bool IsMissing(Result rc) { return IsFsError(rc, 1, 1); }
static bool IsFull(Result rc) { return IsFsError(rc, 30, 45); }

static constexpr char NoMemoryText[] = "Not enough memory, close other connections";

static std::string GetErrorText(Result rc)
{
    if (IsMissing(rc))
        return "There is no such file or folder";
    if (IsFsError(rc, 2, 2))
        return "There already is one with this name";
    if (IsFsError(rc, 7, 7))
        return "Something else uses it now";
    if (IsFsError(rc, 8, 8))
        return "The folder isn't empty";
    if (IsFull(rc))
        return "The SD card is full";
    if (IsFsError(rc, 6002, 6029))
        return "That name can't be used";
    char text[32];
    snprintf(text, sizeof(text), "SD card error 0x%x", rc);
    return text;
}

// what the client calls a path, always from / on. .. stops there, so it can't leave the folder
static std::string JoinPath(const std::string& folder, const std::string& path)
{
    const std::string all = path.starts_with('/') ? path : folder + '/' + path;
    std::string out;
    for (size_t start = 0; start < all.size();)
    {
        const size_t end = std::min(all.find('/', start), all.size());
        const std::string part = all.substr(start, end - start);
        start = end + 1;
        if (part == "..")
            out.resize(out.empty() ? 0 : out.rfind('/'));
        else if (!part.empty() && part != ".")
            out += '/' + part;
    }
    return out.empty() ? "/" : out;
}

// and where it is on the sd card
static bool GetFsPath(const std::string& folder, const std::string& path, FsPath* out)
{
    const std::string full = JoinPath("/", folder + path);
    // fs could take a \ for a /
    if (full.size() >= sizeof(out->Text) || full.find('\\') != std::string::npos)
        return false;
    *out = {};
    memcpy(out->Text, full.data(), full.size());
    return true;
}

static Result GetFileSize(const FsPath& path, s64* out)
{
    FsFile file;
    Result rc = fsFsOpenFile(g_Sd, path.Text, FsOpenMode_Read, &file);
    if (R_FAILED(rc))
        return rc;
    rc = fsFileGetSize(&file, out);
    fsFileClose(&file);
    return rc;
}

// ---- transfers

// one thread uses the network and one the sd card, so that neither has to wait for the other.
// both go through the chunks in the same order, one of size 0 is the end
struct Pipe
{
    u8*                 Chunks[ChunkCount] = {};
    size_t              Sizes[ChunkCount] = {};
    size_t              ChunkSize = 0;
    Semaphore           Free, Full;
    FsFile*             File = nullptr;
    s64                 Offset = 0, End = 0;
    std::atomic<bool>   IsStopped = false;
    std::atomic<Result> Error = 0; // of the sd card
    Thread              Worker;
    bool                HasWorker = false;

    ~Pipe()
    {
        Finish();
        for (u8* chunk : Chunks)
            free(chunk);
    }
    // false without enough memory
    bool Start(ThreadFunc worker);
    // also if nothing was moved
    void Finish();
};

bool Pipe::Start(ThreadFunc worker)
{
    if (!Heap_HasRoom(ChunkCount * ChunkSize + FreeSize))
        return false;
    for (u8*& chunk : Chunks)
        if ((chunk = (u8*)memalign(0x1000, ChunkSize)) == nullptr)
            return false;
    semaphoreInit(&Free, ChunkCount);
    semaphoreInit(&Full, 0);
    if (R_FAILED(threadCreate(&Worker, worker, this, nullptr, WorkerStackSize, Priority, -2)))
        return false;
    HasWorker = R_SUCCEEDED(threadStart(&Worker));
    if (!HasWorker)
        threadClose(&Worker);
    return HasWorker;
}

void Pipe::Finish()
{
    if (!HasWorker)
        return;
    // if it still waits, this is the end
    IsStopped = true;
    semaphoreSignal(&Free);
    semaphoreSignal(&Full);
    threadWaitForExit(&Worker);
    threadClose(&Worker);
    HasWorker = false;
}

static void WriteWorker(void* arg)
{
    Pipe& pipe = *(Pipe*)arg;
    for (int i = 0;; i = (i + 1) % ChunkCount)
    {
        semaphoreWait(&pipe.Full);
        if (pipe.Sizes[i] == 0)
            break;
        // after an error it only gives the chunks back
        if (pipe.Error == 0)
            pipe.Error = fsFileWrite(pipe.File, pipe.Offset, pipe.Chunks[i], pipe.Sizes[i], FsWriteOption_None);
        pipe.Offset += pipe.Sizes[i];
        semaphoreSignal(&pipe.Free);
    }
}

static void ReadWorker(void* arg)
{
    Pipe& pipe = *(Pipe*)arg;
    for (int i = 0;; i = (i + 1) % ChunkCount)
    {
        semaphoreWait(&pipe.Free);
        u64 size = 0;
        if (pipe.Offset < pipe.End && !pipe.IsStopped)
        {
            pipe.Error = fsFileRead(pipe.File, pipe.Offset, pipe.Chunks[i], std::min<u64>(pipe.End - pipe.Offset, pipe.ChunkSize), FsReadOption_None, &size);
            if (pipe.Error != 0)
                size = 0;
        }
        pipe.Offset += size;
        pipe.Sizes[i] = size;
        semaphoreSignal(&pipe.Full);
        if (size == 0)
            break;
    }
}

// ---- a client

// for the next transfer. those that run keep what they have
static size_t GetBufferSize(size_t size)
{
    const int count = CountClients();
    return count <= MaxFastClients ? size : count <= 2 * MaxFastClients ? size / 2 : size / 4;
}

enum ListFormat
{
    ListFormat_Long,
    ListFormat_Names,
    ListFormat_Facts,
};

class Session
{
public:
    explicit Session(Client& client) : m_Client(client), m_Control(client.Socket), m_HasLogin(!client.Settings.NeedsLogin) {}
    ~Session()
    {
        Close(m_Data);
        Close(m_Passive);
    }
    void Run();

private:
    enum LineResult { LineResult_Ok, LineResult_Gone, LineResult_Idle };

    // all of these are false when the session has to end
    __attribute__((format(printf, 3, 4))) bool Reply(int code, const char* format, ...);
    bool ReplyError(Result rc) { return Reply(IsFull(rc) ? 452 : 550, "%s", GetErrorText(rc).c_str()); }
    bool ReplyMoved(Result rc, bool ok);
    bool Handle();
    bool LogIn(const std::string& password);
    bool OpenPassive(bool extended);
    bool ChangeFolder(const std::string& path);
    bool List(const std::string& path, ListFormat format);
    bool SendFacts(const std::string& path);
    bool SendFileInfo(const std::string& path, bool wants_size);
    bool Download(const std::string& path, s64 offset);
    bool Upload(const std::string& path, s64 offset, bool appends);
    bool Rename(const std::string& from, const std::string& to);

    bool       IsEnding() const { return m_Client.IsEnding; }
    void       Wait(u64 ms);
    LineResult ReadLine();
    bool       SendAll(int socket, const void* data, size_t size);
    bool       SendData(const void* data, size_t size) { return SendAll(m_Data, data, size); }
    size_t     Receive(u8* out, size_t size, bool* ok, bool* is_end);
    bool       WantsAbort();
    bool       OpenData(bool* is_open);
    bool       GetPath(const std::string& path, FsPath* out) const { return GetFsPath(m_Client.Settings.Folder, JoinPath(m_Folder, path), out); }
    std::string GetFacts(const FsPath& path, bool is_folder, s64 size);
    // false if the connection was lost
    bool       MoveUpload(Pipe& pipe);
    bool       MoveDownload(Pipe& pipe);
    void       DiscardData();
    void       ShowTransfer(const std::string& path, bool is_upload, u64 offset, u64 size);
    void       CountMoved(size_t size);

    Client&     m_Client;
    int         m_Control, m_Passive = -1, m_Data = -1;
    bool        m_HasLogin;
    const u64   m_ConnectedAt = NowMs();
    int         m_WrongLogins = 0;
    std::string m_User;
    std::string m_Folder = "/";
    std::string m_RenameFrom; // empty if there is none
    s64         m_Offset = 0; // where the next transfer starts

    char        m_Received[LineSize];
    size_t      m_ReceivedSize = 0, m_ReceivedUsed = 0;
    std::string m_Line;

    u64         m_SpeedSince = 0, m_SpeedMoved = 0; // for the menu

    FsDirectoryEntry m_Entries[8];
};

void Session::Wait(u64 ms)
{
    const u64 end = NowMs() + ms;
    while (!IsEnding() && NowMs() < end)
        svcSleepThread(WaitMs * 1000000ll);
}

bool Session::SendAll(int socket, const void* data, size_t size)
{
    const u8* next = (const u8*)data;
    u64 last_ms = NowMs();
    while (size != 0)
    {
        const ssize_t sent = send(socket, next, size, 0);
        if (sent > 0)
        {
            next += sent;
            size -= sent;
            last_ms = NowMs();
            if (socket == m_Data)
                CountMoved(sent);
        }
        else if (sent == 0 || (errno != EINTR && !IsTimeout(errno)))
            return false;
        else if (NowMs() > last_ms + StalledMs || (socket == m_Data && WantsAbort()))
            return false;
        else if (socket == m_Data)
            CountMoved(0);
        if (IsEnding() && size != 0)
            return false;
    }
    return true;
}

// until it's full
size_t Session::Receive(u8* out, size_t size, bool* ok, bool* is_end)
{
    size_t received = 0;
    u64 last_ms = NowMs();
    *ok = true;
    while (received < size && !*is_end && *ok)
    {
        const ssize_t count = recv(m_Data, out + received, size - received, 0);
        if (count > 0)
        {
            received += count;
            last_ms = NowMs();
            CountMoved(count);
        }
        else if (count == 0)
            *is_end = true;
        else if (errno != EINTR && !IsTimeout(errno))
            *ok = false;
        else
        {
            CountMoved(0);
            *ok = NowMs() <= last_ms + StalledMs && !WantsAbort();
        }
        *ok = *ok && !IsEnding();
    }
    return received;
}

// some clients send ABOR and keep the data connection open until it's answered
bool Session::WantsAbort()
{
    pollfd wait = { m_Control, POLLIN, 0 };
    if (poll(&wait, 1, 0) <= 0)
        return false;
    char text[64];
    const ssize_t size = recv(m_Control, text, sizeof(text), MSG_PEEK);
    return size == 0 || (size > 0 && std::string(text, size).find("ABOR") != std::string::npos);
}

bool Session::Reply(int code, const char* format, ...)
{
    char text[FS_MAX_PATH + 128];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    const std::string line = std::to_string(code) + ' ' + text + "\r\n";
    return SendAll(m_Control, line.data(), line.size());
}

// after a transfer or a list
bool Session::ReplyMoved(Result rc, bool ok)
{
    if (R_FAILED(rc))
        return Reply(IsFull(rc) ? 452 : 451, "%s", GetErrorText(rc).c_str());
    return ok ? Reply(226, "Done") : Reply(426, "The connection was lost");
}

Session::LineResult Session::ReadLine()
{
    m_Line.clear();
    // logging in has to be done in time, not only the next line
    const u64 start = m_HasLogin ? NowMs() : m_ConnectedAt;
    while (true)
    {
        while (m_ReceivedUsed < m_ReceivedSize)
        {
            const char c = m_Received[m_ReceivedUsed++];
            if (c == '\n')
            {
                if (m_Line.ends_with('\r'))
                    m_Line.pop_back();
                return LineResult_Ok;
            }
            // one that is too long fails, it must not become another path
            if (m_Line.size() <= LineSize)
                m_Line += c;
        }
        if (IsEnding())
            return LineResult_Gone;
        const u64 idle_ms = m_HasLogin ? g_IdleMinutes * 60000ull : LoginMs;
        if (idle_ms != 0 && NowMs() > start + idle_ms)
            return LineResult_Idle;
        pollfd wait = { m_Control, POLLIN, 0 };
        const int ready = poll(&wait, 1, WaitMs);
        if (ready == 0 || (ready < 0 && errno == EINTR))
            continue;
        if (ready < 0)
            return LineResult_Gone;
        const ssize_t size = recv(m_Control, m_Received, sizeof(m_Received), 0);
        if (size < 0 && (errno == EINTR || IsTimeout(errno)))
            continue;
        if (size <= 0)
            return LineResult_Gone;
        m_ReceivedSize = size;
        m_ReceivedUsed = 0;
    }
}

bool Session::LogIn(const std::string& password)
{
    if (m_HasLogin)
        return Reply(230, "Logged in");
    const ServerSettings& settings = m_Client.Settings;
    if (m_User == settings.User && password == settings.Password)
    {
        m_HasLogin = true;
        return Reply(230, "Logged in");
    }
    Wait(WrongLoginMs);
    if (++m_WrongLogins < MaxWrongLogins)
        return Reply(530, "Wrong user name or password");
    Reply(421, "Wrong user name or password, too many times");
    return false;
}

static void SetTimeouts(int socket)
{
    const timeval wait = { .tv_sec = 0, .tv_usec = WaitMs * 1000 };
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
    setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof(wait));
}

static int g_SocketBufferSize; // only changes while there are no clients

static void SetBufferSizes(int socket, int size)
{
    setsockopt(socket, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
    setsockopt(socket, SOL_SOCKET, SO_SNDBUF, &size, sizeof(size));
}

bool Session::OpenPassive(bool extended)
{
    Close(m_Passive);
    sockaddr_in address = {}, own = {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    socklen_t size = sizeof(address), own_size = sizeof(own);
    m_Passive = socket(AF_INET, SOCK_STREAM, 0);
    bool ok = m_Passive >= 0;
    if (ok)
        SetBufferSizes(m_Passive, GetBufferSize(g_SocketBufferSize)); // the connection gets them from here, later is too late for a large tcp window
    ok = ok && bind(m_Passive, (const sockaddr*)&address, sizeof(address)) == 0 && listen(m_Passive, 1) == 0 &&
        getsockname(m_Passive, (sockaddr*)&address, &size) == 0 && getsockname(m_Control, (sockaddr*)&own, &own_size) == 0;
    if (!ok)
    {
        Close(m_Passive);
        return Reply(425, "Can't open a port for the data");
    }
    const u32 port = ntohs(address.sin_port), ip = ntohl(own.sin_addr.s_addr);
    if (extended)
        return Reply(229, "Entering Extended Passive Mode (|||%u|)", port);
    return Reply(227, "Entering Passive Mode (%u,%u,%u,%u,%u,%u)", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255, port >> 8, port & 255);
}

// after this, a reply has to say how it went
bool Session::OpenData(bool* is_open)
{
    *is_open = false;
    if (m_Passive < 0)
        return Reply(425, "Use passive mode");
    if (!Reply(150, "Opening the data connection"))
        return false;
    const u64 end = NowMs() + ConnectMs;
    while (m_Data < 0 && !IsEnding() && NowMs() < end)
    {
        pollfd wait = { m_Passive, POLLIN, 0 };
        const int ready = poll(&wait, 1, WaitMs);
        if (ready == 0 ? WantsAbort() : ready < 0 && errno != EINTR)
            break;
        if (ready <= 0)
            continue;
        sockaddr_in from = {};
        socklen_t size = sizeof(from);
        m_Data = accept(m_Passive, (sockaddr*)&from, &size);
        if (m_Data < 0)
            break;
        // or another one in the network could take the files
        if (from.sin_addr.s_addr != m_Client.Address)
            Close(m_Data);
    }
    Close(m_Passive);
    if (IsEnding())
        return false;
    if (m_Data < 0)
        return Reply(425, "Can't open the data connection");
    SetTimeouts(m_Data);
    *is_open = true;
    return true;
}

bool Session::ChangeFolder(const std::string& path)
{
    FsPath fs_path;
    FsDirEntryType type;
    if (!GetPath(path, &fs_path) || R_FAILED(fsFsGetEntryType(g_Sd, fs_path.Text, &type)) || type != FsDirEntryType_Dir)
        return Reply(550, "There is no such folder");
    m_Folder = JoinPath(m_Folder, path);
    return Reply(250, "Done");
}

// in the time zone of the console
static bool GetLocalTime(const FsPath& path, tm* out)
{
    FsTimeStampRaw stamp = {};
    if (R_FAILED(fsFsGetFileTimeStampRaw(g_Sd, path.Text, &stamp)) || !stamp.is_valid)
        return false;
    const time_t modified = stamp.modified;
    return gmtime_r(&modified, out) != nullptr;
}

// what MLSD and MDTM need
static bool GetUtcTime(const FsPath& path, tm* out)
{
    tm local;
    if (!GetLocalTime(path, &local))
        return false;
    TimeCalendarTime calendar = {};
    calendar.year = 1900 + local.tm_year;
    calendar.month = 1 + local.tm_mon;
    calendar.day = local.tm_mday;
    calendar.hour = local.tm_hour;
    calendar.minute = local.tm_min;
    calendar.second = local.tm_sec;
    u64 posix = 0;
    s32 count = 0;
    if (R_FAILED(timeToPosixTimeWithMyRule(&calendar, &posix, 1, &count)) || count == 0)
        return false;
    const time_t modified = posix;
    return gmtime_r(&modified, out) != nullptr;
}

static std::string GetTimeText(const tm& time)
{
    char text[32];
    return strftime(text, sizeof(text), "%Y%m%d%H%M%S", &time) != 0 ? text : "";
}

// fs has no time for folders
std::string Session::GetFacts(const FsPath& path, bool is_folder, s64 size)
{
    if (is_folder)
        return "type=dir; ";
    std::string facts = "type=file;size=" + std::to_string(size) + ';';
    if (tm time; GetUtcTime(path, &time))
        facts += "modify=" + GetTimeText(time) + ';';
    return facts + ' ';
}

static std::string GetListLine(const FsPath& path, const char* name, bool is_folder, s64 size)
{
    // without a year, a client would need the same clock
    char date[32] = "Jan  1  1980";
    if (tm time; !is_folder && GetLocalTime(path, &time))
        strftime(date, sizeof(date), "%b %e  %Y", &time);
    return std::string(is_folder ? "drwxr-xr-x" : "-rw-r--r--") + " 1 owner group " + std::to_string(is_folder ? 0 : size) + ' ' + date + ' ' + name;
}

bool Session::List(const std::string& path, ListFormat format)
{
    const std::string shown = JoinPath(m_Folder, path);
    FsPath fs_path;
    if (!GetPath(path, &fs_path))
        return Reply(550, "There is no such folder");
    FsDirEntryType type;
    Result rc = fsFsGetEntryType(g_Sd, fs_path.Text, &type);
    if (R_FAILED(rc))
        return ReplyError(rc);
    const bool is_folder = type == FsDirEntryType_Dir;
    if (!is_folder && format == ListFormat_Facts)
        return Reply(501, "That isn't a folder");
    FsDir folder;
    s64 file_size = 0;
    rc = is_folder ? fsFsOpenDirectory(g_Sd, fs_path.Text, FsDirOpenMode_ReadDirs | FsDirOpenMode_ReadFiles, &folder) : GetFileSize(fs_path, &file_size);
    if (R_FAILED(rc))
        return ReplyError(rc);
    bool is_open;
    if (const bool ok = OpenData(&is_open); !is_open)
    {
        if (is_folder)
            fsDirClose(&folder);
        return ok;
    }

    std::string text;
    const auto add = [&](const FsPath& entry_path, const char* name, bool is_dir, s64 size)
    {
        switch (format)
        {
        case ListFormat_Long:  text += GetListLine(entry_path, name, is_dir, size); break;
        case ListFormat_Names: text += name; break;
        case ListFormat_Facts: text += GetFacts(entry_path, is_dir, size) + name; break;
        }
        text += "\r\n";
    };
    bool ok = true;
    u64 sent_ms = NowMs();
    if (!is_folder)
        add(fs_path, shown.c_str() + shown.rfind('/') + 1, false, file_size);
    while (is_folder && ok)
    {
        s64 count = 0;
        rc = fsDirRead(&folder, &count, std::size(m_Entries), m_Entries);
        if (R_FAILED(rc) || count <= 0)
            break;
        for (s64 i = 0; i < count; i++)
        {
            const FsDirectoryEntry& entry = m_Entries[i];
            FsPath entry_path;
            // without its time if the path is too long
            (void)GetFsPath(fs_path.Text, std::string("/") + entry.name, &entry_path);
            add(entry_path, entry.name, entry.type == FsDirEntryType_Dir, entry.file_size);
        }
        // the client would give up if nothing came for too long
        if (text.size() >= ListSize || NowMs() > sent_ms + 1000)
        {
            ok = SendData(text.data(), text.size());
            text.clear();
            sent_ms = NowMs();
        }
        ok = ok && !IsEnding();
    }
    if (is_folder)
        fsDirClose(&folder);
    ok = ok && SendData(text.data(), text.size());
    Close(m_Data);
    return ReplyMoved(rc, ok);
}

bool Session::SendFacts(const std::string& path)
{
    FsPath fs_path;
    if (!GetPath(path, &fs_path))
        return Reply(550, "There is no such file or folder");
    FsDirEntryType type;
    Result rc = fsFsGetEntryType(g_Sd, fs_path.Text, &type);
    s64 size = 0;
    if (R_SUCCEEDED(rc) && type == FsDirEntryType_File)
        rc = GetFileSize(fs_path, &size);
    if (R_FAILED(rc))
        return ReplyError(rc);
    const std::string text = "250-Facts\r\n " + GetFacts(fs_path, type == FsDirEntryType_Dir, size) + JoinPath(m_Folder, path) + "\r\n250 End\r\n";
    return SendAll(m_Control, text.data(), text.size());
}

bool Session::SendFileInfo(const std::string& path, bool wants_size)
{
    FsPath fs_path;
    FsDirEntryType type;
    s64 size;
    tm time;
    if (!GetPath(path, &fs_path) || R_FAILED(fsFsGetEntryType(g_Sd, fs_path.Text, &type)) || type != FsDirEntryType_File)
        return Reply(550, "There is no such file");
    if (!wants_size)
        return GetUtcTime(fs_path, &time) ? Reply(213, "%s", GetTimeText(time).c_str()) : Reply(550, "Its time isn't known");
    const Result rc = GetFileSize(fs_path, &size);
    return R_SUCCEEDED(rc) ? Reply(213, "%lld", (long long)size) : ReplyError(rc);
}

void Session::ShowTransfer(const std::string& path, bool is_upload, u64 offset, u64 size)
{
    m_Client.IsUpload = is_upload;
    m_Client.Moved = m_SpeedMoved = offset;
    m_Client.Size = size;
    m_Client.Speed = 0;
    m_SpeedSince = NowMs();
    mutexLock(&g_Lock);
    m_Client.File = path;
    mutexUnlock(&g_Lock);
}

void Session::CountMoved(size_t size)
{
    m_Client.Moved += size;
    const u64 now = NowMs(), ms = now - m_SpeedSince, moved = m_Client.Moved - m_SpeedMoved;
    // the first one a bit earlier
    if (ms < 1000 && (m_Client.Speed != 0 || ms < 250))
        return;
    m_Client.Speed = moved * 1000 / ms;
    if (ms < 1000)
        return;
    m_SpeedSince = now;
    m_SpeedMoved = m_Client.Moved;
}

bool Session::MoveUpload(Pipe& pipe)
{
    bool ok = true, is_end = false;
    for (int i = 0;; i = (i + 1) % ChunkCount)
    {
        semaphoreWait(&pipe.Free);
        // what came before the connection was lost is kept, so that the client can go on from there
        pipe.Sizes[i] = ok && !is_end && pipe.Error == 0 ? Receive(pipe.Chunks[i], pipe.ChunkSize, &ok, &is_end) : 0;
        const bool is_last = pipe.Sizes[i] == 0;
        semaphoreSignal(&pipe.Full);
        if (is_last)
            break;
    }
    pipe.Finish();
    return ok;
}

bool Session::MoveDownload(Pipe& pipe)
{
    bool ok = true;
    for (int i = 0;; i = (i + 1) % ChunkCount)
    {
        semaphoreWait(&pipe.Full);
        if (pipe.Sizes[i] == 0)
            break;
        ok = ok && !IsEnding() && !WantsAbort() && SendData(pipe.Chunks[i], pipe.Sizes[i]);
        pipe.IsStopped = !ok;
        semaphoreSignal(&pipe.Free);
    }
    pipe.Finish();
    // or the file got shorter meanwhile
    return ok && pipe.Offset == pipe.End;
}

// a client that still sends would lose the reply if the connection was closed right after it
void Session::DiscardData()
{
    char text[LineSize];
    const u64 end = NowMs() + DiscardMs;
    while (!IsEnding() && NowMs() < end)
    {
        const ssize_t size = recv(m_Data, text, sizeof(text), 0);
        if (size == 0 || (size < 0 && errno != EINTR && !IsTimeout(errno)))
            return;
    }
}

bool Session::Download(const std::string& path, s64 offset)
{
    FsPath fs_path;
    if (!GetPath(path, &fs_path))
        return Reply(550, "There is no such file");
    FsFile file;
    Result rc = fsFsOpenFile(g_Sd, fs_path.Text, FsOpenMode_Read, &file);
    if (R_FAILED(rc))
        return ReplyError(rc);
    s64 size = 0;
    rc = fsFileGetSize(&file, &size);
    if (R_FAILED(rc) || offset > size)
    {
        fsFileClose(&file);
        return R_FAILED(rc) ? ReplyError(rc) : Reply(550, "The file is shorter than that");
    }
    bool is_open;
    if (const bool ok = OpenData(&is_open); !is_open)
    {
        fsFileClose(&file);
        return ok;
    }
    Pipe pipe;
    pipe.ChunkSize = GetBufferSize(MaxChunkSize);
    pipe.File = &file;
    pipe.Offset = offset;
    pipe.End = size;
    const bool has_started = pipe.Start(ReadWorker);
    bool ok = false;
    if (has_started)
    {
        ShowTransfer(JoinPath(m_Folder, path), false, offset, size);
        ok = MoveDownload(pipe);
        ShowTransfer("", false, 0, 0);
    }
    fsFileClose(&file);
    Close(m_Data);
    return has_started ? ReplyMoved(pipe.Error, ok) : Reply(451, NoMemoryText);
}

bool Session::Upload(const std::string& path, s64 offset, bool appends)
{
    const std::string shown = JoinPath(m_Folder, path);
    FsPath fs_path;
    if (!GetPath(path, &fs_path) || shown == "/")
        return Reply(553, "That name can't be used");
    FsDirEntryType type;
    Result rc = fsFsGetEntryType(g_Sd, fs_path.Text, &type);
    if (R_FAILED(rc) && !IsMissing(rc))
        return ReplyError(rc);
    const bool exists = R_SUCCEEDED(rc);
    if (exists && type != FsDirEntryType_File)
        return Reply(550, "There is a folder with this name");
    FsFile file;
    const auto open = [&] { return fsFsOpenFile(g_Sd, fs_path.Text, FsOpenMode_Write | FsOpenMode_Append, &file); };
    s64 size = 0;
    if (exists)
    {
        rc = open();
        if (R_SUCCEEDED(rc) && R_FAILED(rc = fsFileGetSize(&file, &size)))
            fsFileClose(&file);
        if (R_FAILED(rc))
            return ReplyError(rc);
    }
    // sooner than after the data was sent
    else if (FsPath parent; !GetPath(shown.substr(0, shown.rfind('/') + 1), &parent) || R_FAILED(fsFsGetEntryType(g_Sd, parent.Text, &type)) || type != FsDirEntryType_Dir)
        return Reply(550, "There is no such folder");
    if (appends)
        offset = size;
    // before anything is changed, there may not be enough memory
    Pipe pipe;
    pipe.ChunkSize = GetBufferSize(MaxChunkSize);
    pipe.File = &file;
    pipe.Offset = offset;
    bool is_open = false, ok = true;
    if (offset > size)
        ok = Reply(550, "The file is shorter than that");
    else if (!pipe.Start(WriteWorker))
        ok = Reply(451, NoMemoryText);
    else
        ok = OpenData(&is_open);
    if (!is_open)
    {
        if (exists)
            fsFileClose(&file);
        return ok;
    }

    // only now, or a connection that fails would take the old file with it
    if (exists)
        rc = offset != size ? fsFileSetSize(&file, offset) : 0;
    else
    {
        rc = fsFsCreateFile(g_Sd, fs_path.Text, 0, 0);
        if (R_SUCCEEDED(rc))
            rc = open();
    }
    const bool has_file = exists || R_SUCCEEDED(rc);
    if (R_SUCCEEDED(rc))
    {
        ShowTransfer(shown, true, offset, 0);
        ok = MoveUpload(pipe);
        rc = pipe.Error;
        ShowTransfer("", false, 0, 0);
    }
    if (has_file)
    {
        const Result flushed = fsFileFlush(&file);
        rc = R_FAILED(rc) ? rc : flushed;
        fsFileClose(&file);
        // then other programs see its size too
        fsFsCommit(g_Sd);
    }
    if (R_FAILED(rc) && !IsFull(rc))
        Overlay_Log("can't write %s: 0x%x", fs_path.Text, rc);
    const bool goes_on = ReplyMoved(rc, ok);
    if (R_FAILED(rc))
        DiscardData();
    Close(m_Data);
    return goes_on;
}

bool Session::Rename(const std::string& from, const std::string& to)
{
    FsPath from_path, to_path;
    if (!GetPath(from, &from_path) || !GetPath(to, &to_path))
        return Reply(553, "That name can't be used");
    FsDirEntryType type;
    Result rc = fsFsGetEntryType(g_Sd, from_path.Text, &type);
    if (R_SUCCEEDED(rc))
        rc = (type == FsDirEntryType_Dir ? fsFsRenameDirectory : fsFsRenameFile)(g_Sd, from_path.Text, to_path.Text);
    if (R_FAILED(rc))
        return ReplyError(rc);
    fsFsCommit(g_Sd);
    return Reply(250, "Done");
}

// in a reply, a " is written twice
static std::string Quote(const std::string& path)
{
    std::string text = "\"";
    for (const char c : path)
        text += c == '"' ? "\"\"" : std::string(1, c);
    return text + '"';
}

bool Session::Handle()
{
    if (m_Line.size() > LineSize)
        return Reply(500, "That's too long");
    // fs would only read the path up to there, and that part wasn't checked
    if (m_Line.find('\0') != std::string::npos)
        return Reply(501, "That name can't be used");
    // telnet codes can come before an abort
    size_t start = 0;
    while (start < m_Line.size() && !isalpha((unsigned char)m_Line[start]))
        start++;
    const size_t end = std::min(m_Line.find(' ', start), m_Line.size());
    const std::string command = m_Line.substr(start, end - start);
    // one space, others belong to the name
    const std::string arg = m_Line.substr(std::min(end + 1, m_Line.size()));
    const auto is = [&](auto... names) { return (... || (strcasecmp(command.c_str(), names) == 0)); };

    if (is("USER"))
    {
        m_User = arg;
        return m_HasLogin ? Reply(230, "Logged in") : Reply(331, "Enter the password");
    }
    if (is("PASS"))
        return LogIn(arg);
    if (is("QUIT"))
    {
        Reply(221, "Bye");
        return false;
    }
    if (is("SYST"))
        return Reply(215, "UNIX Type: L8");
    if (is("NOOP"))
        return Reply(200, "Done");
    if (is("FEAT"))
    {
        static constexpr char features[] = "211-Features\r\n EPSV\r\n MDTM\r\n MLST type*;size*;modify*;\r\n PASV\r\n REST STREAM\r\n SIZE\r\n TVFS\r\n UTF8\r\n211 End\r\n";
        return SendAll(m_Control, features, sizeof(features) - 1);
    }
    if (is("OPTS"))
        return strncasecmp(arg.c_str(), "UTF8", 4) == 0 || strncasecmp(arg.c_str(), "MLST", 4) == 0 ? Reply(200, "Done") : Reply(501, "Not supported");
    if (is("AUTH"))
        return Reply(502, "Encryption isn't supported");
    if (!m_HasLogin)
        return Reply(530, "Log in first");

    const std::string rename_from = std::exchange(m_RenameFrom, "");
    // other commands can come between REST and the transfer, but not all
    const s64 offset = is("PASV", "EPSV", "TYPE") ? m_Offset : std::exchange(m_Offset, 0);

    if (is("TYPE"))
        return !arg.empty() && strchr("AaIiLl", arg[0]) != nullptr ? Reply(200, "Done") : Reply(504, "Not supported");
    if (is("MODE", "STRU"))
        return strcasecmp(arg.c_str(), is("MODE") ? "S" : "F") == 0 ? Reply(200, "Done") : Reply(504, "Not supported");
    if (is("PASV"))
        return OpenPassive(false);
    if (is("EPSV"))
        return strcasecmp(arg.c_str(), "ALL") == 0 ? Reply(200, "Done") : arg == "2" ? Reply(522, "Use (1)") : OpenPassive(true);
    if (is("PORT", "EPRT"))
        return Reply(502, "Use passive mode");
    if (is("PWD", "XPWD"))
        return Reply(257, "%s", Quote(m_Folder).c_str());
    if (is("CWD", "XCWD"))
        return ChangeFolder(arg);
    if (is("CDUP", "XCUP"))
        return ChangeFolder("..");
    if (is("LIST", "NLST"))
    {
        // options like in ls -la
        size_t path = 0;
        while (path < arg.size() && arg[path] == '-')
            path = std::min(arg.find_first_not_of(' ', std::min(arg.find(' ', path), arg.size())), arg.size());
        return List(arg.substr(path), is("NLST") ? ListFormat_Names : ListFormat_Long);
    }
    if (is("MLSD"))
        return List(arg, ListFormat_Facts);
    if (is("MLST"))
        return SendFacts(arg);
    if (is("SIZE", "MDTM"))
        return SendFileInfo(arg, is("SIZE"));
    if (is("REST"))
    {
        char* rest = nullptr;
        errno = 0;
        const long long value = strtoll(arg.c_str(), &rest, 10);
        if (arg.empty() || *rest != 0 || value < 0 || errno != 0)
            return Reply(501, "That isn't a position");
        m_Offset = value;
        return Reply(350, "The next transfer starts at %lld", value);
    }
    if (is("RETR"))
        return Download(arg, offset);
    // nothing is moving when this is read
    if (is("ABOR"))
    {
        Close(m_Passive);
        return Reply(226, "Done");
    }
    if (is("STAT"))
        return Reply(211, "Everything works");
    if (is("ALLO"))
        return Reply(202, "Not needed");

    if (!is("STOR", "APPE", "DELE", "MKD", "XMKD", "RMD", "XRMD", "RNFR", "RNTO"))
        return Reply(502, "Not supported");
    if (g_IsReadOnly)
        return Reply(550, "Changes are turned off on the console");
    if (arg.empty())
        return Reply(501, "The name is missing");
    if (is("STOR", "APPE"))
        return Upload(arg, offset, is("APPE"));
    if (is("RNTO"))
        return rename_from.empty() ? Reply(503, "Use RNFR first") : Rename(rename_from, arg);

    const std::string shown = JoinPath(m_Folder, arg);
    FsPath path;
    if (!GetPath(arg, &path) || shown == "/")
        return Reply(550, "That name can't be used");
    if (is("RNFR"))
    {
        FsDirEntryType type;
        const Result rc = fsFsGetEntryType(g_Sd, path.Text, &type);
        if (R_FAILED(rc))
            return ReplyError(rc);
        m_RenameFrom = shown;
        return Reply(350, "Now the new name");
    }
    const bool makes = is("MKD", "XMKD");
    const Result rc = makes ? fsFsCreateDirectory(g_Sd, path.Text) : is("DELE") ? fsFsDeleteFile(g_Sd, path.Text) : fsFsDeleteDirectory(g_Sd, path.Text);
    if (R_FAILED(rc))
        return ReplyError(rc);
    fsFsCommit(g_Sd);
    return makes ? Reply(257, "%s", Quote(shown).c_str()) : Reply(250, "Done");
}

void Session::Run()
{
    if (!Reply(220, "Ready"))
        return;
    LineResult line = ReadLine();
    while (line == LineResult_Ok && Handle())
        line = ReadLine();
    if (line == LineResult_Idle)
        Reply(421, "Nothing happened for too long");
    else if (IsEnding())
        Reply(421, "The console closed the connection");
}

static void ClientThread(void* arg)
{
    Client& client = *(Client*)arg;
    if (const std::unique_ptr<Session> session(new (std::nothrow) Session(client)); session != nullptr)
        session->Run();
    Close(client.Socket);
    client.State = ClientState_Done;
}

// ---- the server

static void CloseEndedClients()
{
    for (Client& client : g_Clients)
        if (client.State == ClientState_Done)
        {
            threadWaitForExit(&client.Handle);
            threadClose(&client.Handle);
            client.State = ClientState_Free;
        }
}

static void EndClients()
{
    for (Client& client : g_Clients)
        client.IsEnding = true;
    while (CountClients() != 0)
    {
        CloseEndedClients();
        svcSleepThread(10000000);
    }
}

static void AddClient(int socket, const sockaddr_in& from, const ServerSettings& settings)
{
    static u32 last_id;
    CloseEndedClients();
    Client* client = std::find_if(g_Clients, g_Clients + MaxServerClients, [](const Client& c) { return c.State == ClientState_Free; });
    const auto refuse = [&]
    {
        static constexpr char text[] = "421 Too many connections\r\n";
        send(socket, text, sizeof(text) - 1, 0);
        close(socket);
    };
    if (client == g_Clients + MaxServerClients)
        return refuse();

    const int on = 1;
    setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on)); // or the second of two short replies waits 40 ms
    // or a pc that went to sleep keeps its place for hours
    static constexpr int idle_seconds = 60, interval_seconds = 10, tries = 6;
    setsockopt(socket, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
    setsockopt(socket, IPPROTO_TCP, TCP_KEEPIDLE, &idle_seconds, sizeof(idle_seconds));
    setsockopt(socket, IPPROTO_TCP, TCP_KEEPINTVL, &interval_seconds, sizeof(interval_seconds));
    setsockopt(socket, IPPROTO_TCP, TCP_KEEPCNT, &tries, sizeof(tries));
    setsockopt(socket, SOL_SOCKET, SO_OOBINLINE, &on, sizeof(on)); // clients send ABOR as urgent
    SetTimeouts(socket);

    client->Socket = socket;
    client->IsEnding = false;
    client->Settings = settings;
    if (R_FAILED(threadCreate(&client->Handle, ClientThread, client, nullptr, StackSize, Priority, -2)))
        return refuse();
    mutexLock(&g_Lock);
    client->Address = from.sin_addr.s_addr;
    client->Id = ++last_id;
    client->State = ClientState_Running;
    mutexUnlock(&g_Lock);
    if (R_FAILED(threadStart(&client->Handle)))
    {
        threadClose(&client->Handle);
        client->State = ClientState_Free;
        refuse();
    }
}

static Result OpenSockets()
{
    Result rc = 0;
    for (const u32 size : { SocketBufferSize, SmallSocketBufferSize })
        // each thread that waits needs one, with less they take turns
        for (const u32 sessions : { MaxServerClients + 1u, 9u, 5u, 2u })
        {
            SocketInitConfig config = {};
            config.tcp_tx_buf_size = config.tcp_rx_buf_size = SmallSocketBufferSize;
            config.tcp_tx_buf_max_size = config.tcp_rx_buf_max_size = size;
            config.sb_efficiency = MaxFastClients; // the memory for all sockets is enough for this many with the largest buffers in both directions
            config.num_bsd_sessions = sessions;
            config.bsd_service_type = BsdServiceType_Auto;
            rc = socketInitialize(&config);
            if (R_SUCCEEDED(rc))
            {
                g_SocketBufferSize = size;
                if (size != SocketBufferSize || sessions <= MaxServerClients)
                    Overlay_Log("the network only has %u sessions and buffers of %u KB, so copying can be slower", sessions, size / 1024);
                return 0;
            }
        }
    return rc;
}

struct OpenError
{
    ServerError What;
    u32         Code;
};

// what only the thread of the server uses
static struct
{
    ServerSettings Settings;
    bool           HasSockets, WasTimeOpened;
    int            Listener = -1;
} g_Server;

static OpenError Open()
{
    auto& s = g_Server;
    if (!Overlay_OpenSdCard() || (g_Sd = fsdevGetDeviceFileSystem("sdmc")) == nullptr)
        return { ServerError_SdCard, fsdevGetLastResult() };
    FsPath folder;
    FsDirEntryType type = FsDirEntryType_File;
    const Result found = GetFsPath(s.Settings.Folder, "", &folder) ? fsFsGetEntryType(g_Sd, folder.Text, &type) : 0;
    if (type != FsDirEntryType_Dir)
        return { ServerError_NoFolder, found };
    // for the time zone. MLSD has no times without it
    if (!std::exchange(s.WasTimeOpened, true))
        if (const Result rc = timeInitialize(); R_FAILED(rc))
            Overlay_Log("can't get the time zone: 0x%x", rc);
    if (!s.HasSockets)
    {
        if (const Result rc = OpenSockets(); R_FAILED(rc))
            return { ServerError_Network, rc };
        s.HasSockets = true;
    }
    s.Listener = socket(AF_INET, SOCK_STREAM, 0);
    if (s.Listener < 0)
        return { ServerError_Network, (u32)errno };
    const int on = 1;
    setsockopt(s.Listener, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(s.Settings.Port);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s.Listener, (const sockaddr*)&address, sizeof(address)) == 0 && listen(s.Listener, MaxServerClients) == 0)
        return {};
    const int error = errno;
    Close(s.Listener);
    // the console can refuse ports below 1024
    return { error == EADDRINUSE || error == EACCES ? ServerError_Port : ServerError_Network, (u32)error };
}

static void CloseSockets()
{
    auto& s = g_Server;
    Close(s.Listener);
    EndClients();
    if (s.HasSockets)
        socketExit();
    s.HasSockets = false;
}

// false if the listener broke, like after sleep
static bool Accept()
{
    auto& s = g_Server;
    pollfd wait = { s.Listener, POLLIN, 0 };
    const int ready = poll(&wait, 1, WaitMs);
    if (ready == 0 || (ready < 0 && errno == EINTR))
        return true;
    if (ready < 0 || (wait.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0)
        return false;
    sockaddr_in from = {};
    socklen_t size = sizeof(from);
    const int socket = accept(s.Listener, (sockaddr*)&from, &size);
    if (socket < 0)
        return errno == EINTR || errno == ECONNABORTED || IsTimeout(errno);
    AddClient(socket, from, s.Settings);
    return true;
}

static void SetState(ServerState state, OpenError error)
{
    static OpenError logged;
    mutexLock(&g_Lock);
    // it was turned off or on, or changed meanwhile
    if (g_IsOn == (state != ServerState_Off) && (!g_IsOn || !NeedsRestart(g_Settings, g_Server.Settings)))
    {
        g_State = state;
        g_Error = error.What;
        g_Code = error.Code;
        condvarWakeAll(&g_WasTurnedOff);
    }
    mutexUnlock(&g_Lock);
    if (error.What != ServerError_None && (error.What != logged.What || error.Code != logged.Code))
    {
        static constexpr const char* what[] = { "", "open the SD card", "use the network", "use the port", "find the folder" };
        Overlay_Log("can't %s: 0x%x", what[error.What], error.Code);
    }
    logged = error;
}

// true if it's another one. then the connections to the old one are dead, but wouldn't end for a while
static bool UpdateAddress()
{
    static u64 asked_at;
    static u32 last;
    if (asked_at != 0 && NowMs() < asked_at + AddressMs)
        return false;
    asked_at = NowMs();
    u32 address = gethostid();
    if (address == htonl(INADDR_LOOPBACK) || address == INADDR_LOOPBACK)
        address = 0;
    mutexLock(&g_Lock);
    g_Address = address;
    mutexUnlock(&g_Lock);
    if (address == 0 || address == last)
        return false;
    return std::exchange(last, address) != 0;
}

static void ServerThread(void*)
{
    auto& s = g_Server;
    int failures = 0;
    while (true)
    {
        mutexLock(&g_Lock);
        // clients are gone here, so nothing has to be done until it's turned on
        while (!g_IsOn && g_State == ServerState_Off)
            condvarWait(&g_WasSet, &g_Lock);
        const bool is_on = g_IsOn;
        const ServerSettings settings = g_Settings;
        mutexUnlock(&g_Lock);

        if (!is_on)
        {
            // the sockets' memory is the plugin's own, so closing them too wouldn't help anyone
            Close(s.Listener);
            EndClients();
            SetState(ServerState_Off, {});
            continue;
        }
        if (NeedsRestart(std::exchange(s.Settings, settings), settings))
        {
            Close(s.Listener);
            EndClients();
        }
        CloseEndedClients();
        if (s.Listener < 0)
        {
            const OpenError error = Open();
            if (error.What != ServerError_None)
            {
                SetState(ServerState_Starting, error);
                // everything new the next time
                if (error.What == ServerError_Network)
                    CloseSockets();
                mutexLock(&g_Lock);
                if (g_IsOn && g_Settings == settings)
                    condvarWaitTimeout(&g_WasSet, &g_Lock, RetryMs * 1000000);
                mutexUnlock(&g_Lock);
                continue;
            }
        }
        if (UpdateAddress())
            EndClients();
        SetState(ServerState_On, {});
        if (Accept())
        {
            failures = 0;
            continue;
        }
        Close(s.Listener);
        if (++failures == MaxFailures)
        {
            CloseSockets();
            failures = 0;
        }
        svcSleepThread(RetryMs * 1000000);
    }
}

Result Server_Start()
{
    mutexInit(&g_Lock);
    condvarInit(&g_WasSet);
    condvarInit(&g_WasTurnedOff);
    Result rc = threadCreate(&g_Thread, ServerThread, nullptr, nullptr, StackSize, Priority, -2);
    if (R_FAILED(rc))
        return rc;
    rc = threadStart(&g_Thread);
    if (R_FAILED(rc))
        threadClose(&g_Thread);
    return rc;
}

void Server_Set(const ServerSettings& settings, bool is_on)
{
    mutexLock(&g_Lock);
    if (is_on && (!g_IsOn || NeedsRestart(g_Settings, settings)))
    {
        g_State = ServerState_Starting;
        g_Error = ServerError_None;
    }
    g_Settings = settings;
    g_IsOn = is_on;
    g_IsReadOnly = settings.IsReadOnly;
    g_IdleMinutes = settings.IdleMinutes;
    condvarWakeAll(&g_WasSet);
    mutexUnlock(&g_Lock);
}

void Server_Stop()
{
    mutexLock(&g_Lock);
    g_IsOn = false;
    condvarWakeAll(&g_WasSet);
    // the server's thread sets this once the clients are gone
    while (g_State != ServerState_Off)
        condvarWait(&g_WasTurnedOff, &g_Lock);
    mutexUnlock(&g_Lock);
}

ServerStatus Server_GetStatus()
{
    ServerStatus status = {};
    mutexLock(&g_Lock);
    status.State = g_IsOn ? g_State : ServerState_Off;
    if (g_IsOn)
    {
        status.Error = g_Error;
        status.Code = g_Code;
        status.Address = g_Address != 0 ? GetAddressText(g_Address) : "";
        for (const Client& client : g_Clients)
            if (client.State == ClientState_Running)
                status.Clients.push_back({ client.Id, GetAddressText(client.Address), client.File, client.IsUpload, client.Moved, client.Size, client.Speed });
    }
    mutexUnlock(&g_Lock);
    return status;
}

void Server_Disconnect(u32 id)
{
    mutexLock(&g_Lock);
    for (Client& client : g_Clients)
        if (client.State == ClientState_Running && client.Id == id)
            client.IsEnding = true;
    mutexUnlock(&g_Lock);
}
