#include "session.h"
#include "clock.h"
#include "files.h"
#include "nx2-imgui/overlay.h"
#include "ring.h"
#include <algorithm>
#include <arpa/inet.h>
#include <charconv>
#include <errno.h>
#include <fcntl.h>
#include <memory>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <new>
#include <poll.h>
#include <string.h>
#include <string_view>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>

static constexpr int    WaitMs = 250;         // the longest for one call. closing a socket may not wake a thread that waits for it
static constexpr u64    LoginMs = 60000;      // after connecting
static constexpr u64    ConnectMs = 30000;    // for the client to open the data connection
static constexpr u64    StallMs = 60000;      // a transfer without progress is given up
static constexpr u64    KeepRingMs = 2000;    // between two files
static constexpr u64    DropMs = 2000;
static constexpr u64    FirstSpeedMs = 250, SpeedMs = 1000;
static constexpr u64    ListSendMs = 1000;
static constexpr size_t MaxLineSize = 1024;
static constexpr size_t ListSendSize = 0x8000, MaxListLine = 0x400;
static constexpr int    LargeBuffer = 0x20000; // of a socket
static constexpr u64    FastSpeed = 0x100000;  // bytes per second
static constexpr size_t SlowSendSize = 0x8000;
static constexpr int    MaxRingSize = 0x100000;
static constexpr int    MaxWrongLogins = 3;
static constexpr s64    ListReadCount = 64;
static constexpr char   NoDataReply[] = "425 There was no data connection";

struct ListBuffer
{
    FsDirectoryEntry Entries[ListReadCount];
    size_t           Size;
    char             Text[ListSendSize + MaxListLine];
};

static void SetOption(int socket, int level, int option, int value) { setsockopt(socket, level, option, &value, sizeof(value)); }

static void SetTimeout(int socket, int option)
{
    const timeval wait = { 0, WaitMs * 1000 };
    setsockopt(socket, SOL_SOCKET, option, &wait, sizeof(wait));
}

static char ToUpper(char c) { return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c; }

static std::string ToUpper(std::string text)
{
    for (char& c : text)
        c = ToUpper(c);
    return text;
}

struct CommandLine
{
    std::string Name, Argument; // the name is in capitals
};

// without the end of the line
static CommandLine ParseLine(std::string_view line)
{
    if (line.ends_with('\r'))
        line.remove_suffix(1);
    // telnet codes can come before ABOR
    const auto is_letter = [](char c) { return ToUpper(c) >= 'A' && ToUpper(c) <= 'Z'; };
    line.remove_prefix(std::find_if(line.begin(), line.end(), is_letter) - line.begin());
    const size_t end = std::min(line.find(' '), line.size());
    return { ToUpper(std::string(line.substr(0, end))), std::string(line.substr(std::min(end + 1, line.size()))) };
}

static bool HasAbort(std::string_view text)
{
    // some clients send this as urgent data before ABOR, and what follows can't be looked at before this was read
    if (text.find("\xFF\xF4") != std::string_view::npos)
        return true;
    for (size_t end; (end = text.find('\n')) != std::string_view::npos; text.remove_prefix(end + 1))
        if (ParseLine(text.substr(0, end)).Name == "ABOR")
            return true;
    return false;
}

static std::string Quote(const std::string& path)
{
    std::string text = "\"";
    for (const char c : path)
        text += c == '"' ? "\"\"" : std::string(1, c);
    return text + '"';
}

static std::string GetErrorReply(Result rc) { return (IsCardFull(rc) ? "452 " : "550 ") + GetErrorText(rc); }

class Session
{
public:
    Session(Connection& connection, const ServerSettings& settings, const SharedState& shared) :
        m_Connection(connection), m_Settings(settings), m_Shared(shared), m_IsLoggedIn(!settings.NeedsLogin)
    {
    }
    void Run();

private:
    using Handler = void (Session::*)(const std::string& argument);

    enum CommandFlags
    {
        Command_BeforeLogin = 1,
        Command_Writes = 2,    // and needs a name
        Command_UsesData = 4,
        Command_KeepsRest = 8, // the position of REST
    };

    struct Command
    {
        const char* Name;
        int         Flags;
        const char* Reply; // or the function
        Handler     Run;
    };

    static const Command Commands[];

    // the control connection
    void ReadLines();
    void HandleLine(const std::string& line);
    void RunCommand(const Command* command, const CommandLine& line);
    void Reply(const std::string& text);
    void ReplyError(Result rc) { Reply(GetErrorReply(rc)); }
    void End(const std::string& reply);
    void Sleep(u64 ms) const;
    bool Resolve(const std::string& name, Path* out);

    // the data connection
    int  GetShare(int size) const;
    bool Listen(u16* port);
    bool OpenData();
    void CloseData();
    void CloseListener();
    bool SendAll(int socket, std::string_view text);
    ssize_t Receive(const Ring::Part& part) const;
    void WaitForMore(bool waits);
    void DropData();
    bool ShouldStop() const;

    // files
    bool PrepareRing();
    bool MoveData(const Path& path, bool is_upload, u64 size);
    void Store(const std::string& name, bool appends);
    void SendList(ListFormat format, const std::string& name);
    bool SendEntries(ListFormat format, const Path& path, FsDir* folder, ListBuffer& list, Result* error);
    void Change(Result rc, const std::string& reply);

    void User(const std::string& argument);
    void Pass(const std::string& argument);
    void Quit(const std::string& argument);
    void Opts(const std::string& argument);
    void Type(const std::string& argument);
    void Mode(const std::string& argument);
    void Stru(const std::string& argument);
    void Pasv(const std::string& argument);
    void Epsv(const std::string& argument);
    void Pwd(const std::string& argument);
    void Cwd(const std::string& argument);
    void Cdup(const std::string& argument);
    void List(const std::string& argument);
    void Nlst(const std::string& argument);
    void Mlsd(const std::string& argument);
    void Mlst(const std::string& argument);
    void Size(const std::string& argument);
    void Mdtm(const std::string& argument);
    void Rest(const std::string& argument);
    void Retr(const std::string& argument);
    void Stor(const std::string& argument);
    void Appe(const std::string& argument);
    void Dele(const std::string& argument);
    void Mkd(const std::string& argument);
    void Rmd(const std::string& argument);
    void Rnfr(const std::string& argument);
    void Rnto(const std::string& argument);
    void Abor(const std::string& argument);

    Connection&           m_Connection;
    const ServerSettings& m_Settings;
    const SharedState&    m_Shared;
    bool                  m_IsDone = false;
    std::string           m_Input;       // what came after the last whole line
    bool                  m_IsTooLong = false; // the line that comes now
    u64                   m_ActiveAt = 0;
    sockaddr_in           m_OwnAddress = {};
    int                   m_Listener = -1, m_Data = -1;
    Ring                  m_Ring;

    bool           m_IsLoggedIn;
    std::string    m_User;
    int            m_WrongLogins = 0;
    std::string    m_Root, m_Folder = "/";
    s64            m_Rest = 0;
    std::string    m_RenameFrom; // empty unless RNFR was the last command
    FsDirEntryType m_RenameType;
};

const Session::Command Session::Commands[] =
{
    { "USER", Command_BeforeLogin, nullptr, &Session::User },
    { "PASS", Command_BeforeLogin, nullptr, &Session::Pass },
    { "QUIT", Command_BeforeLogin, nullptr, &Session::Quit },
    { "SYST", Command_BeforeLogin, "215 UNIX Type: L8" },
    { "NOOP", Command_BeforeLogin, "200 OK" },
    { "FEAT", Command_BeforeLogin, "211-It can do this:\r\n EPSV\r\n MDTM\r\n MLST type*;size*;modify*;\r\n PASV\r\n REST STREAM\r\n SIZE\r\n TVFS\r\n UTF8\r\n211 End" },
    { "OPTS", Command_BeforeLogin, nullptr, &Session::Opts },
    { "AUTH", Command_BeforeLogin, "502 There is no encryption" },
    { "TYPE", Command_KeepsRest, nullptr, &Session::Type },
    { "MODE", 0, nullptr, &Session::Mode },
    { "STRU", 0, nullptr, &Session::Stru },
    { "PASV", Command_KeepsRest, nullptr, &Session::Pasv },
    { "EPSV", Command_KeepsRest, nullptr, &Session::Epsv },
    { "PORT", 0, "502 Only passive mode works" },
    { "EPRT", 0, "502 Only passive mode works" },
    { "PWD",  0, nullptr, &Session::Pwd },
    { "XPWD", 0, nullptr, &Session::Pwd },
    { "CWD",  0, nullptr, &Session::Cwd },
    { "XCWD", 0, nullptr, &Session::Cwd },
    { "CDUP", 0, nullptr, &Session::Cdup },
    { "XCUP", 0, nullptr, &Session::Cdup },
    { "LIST", Command_UsesData, nullptr, &Session::List },
    { "NLST", Command_UsesData, nullptr, &Session::Nlst },
    { "MLSD", Command_UsesData, nullptr, &Session::Mlsd },
    { "MLST", 0, nullptr, &Session::Mlst },
    { "SIZE", 0, nullptr, &Session::Size },
    { "MDTM", 0, nullptr, &Session::Mdtm },
    { "REST", Command_KeepsRest, nullptr, &Session::Rest },
    { "RETR", Command_UsesData, nullptr, &Session::Retr },
    { "STOR", Command_UsesData | Command_Writes, nullptr, &Session::Stor },
    { "APPE", Command_UsesData | Command_Writes, nullptr, &Session::Appe },
    { "DELE", Command_Writes, nullptr, &Session::Dele },
    { "MKD",  Command_Writes, nullptr, &Session::Mkd },
    { "XMKD", Command_Writes, nullptr, &Session::Mkd },
    { "RMD",  Command_Writes, nullptr, &Session::Rmd },
    { "XRMD", Command_Writes, nullptr, &Session::Rmd },
    { "RNFR", Command_Writes, nullptr, &Session::Rnfr },
    { "RNTO", Command_Writes, nullptr, &Session::Rnto },
    { "ABOR", 0, nullptr, &Session::Abor },
    { "STAT", 0, "211 It works" },
    { "ALLO", 0, "202 That isn't needed" },
};

// ---- the control connection

void Session::Run()
{
    const u64 connected_at = m_ActiveAt = NowMs();
    socklen_t size = sizeof(m_OwnAddress);
    getsockname(m_Connection.Socket, (sockaddr*)&m_OwnAddress, &size);
    // the server only starts with a folder that is fine
    Path root;
    MakePath("/", "/", m_Settings.Folder, &root);
    m_Root = root.Shown;
    Reply("220 Nintendo Switch 2");
    while (!m_IsDone)
    {
        const u64 now = NowMs(), idle_ms = m_Shared.IdleMinutes * 60000ull;
        if (m_Connection.IsEnded)
            End("421 The console ended the connection");
        else if (!m_IsLoggedIn && now >= connected_at + LoginMs)
            End("421 That took too long");
        else if (idle_ms != 0 && now >= m_ActiveAt + idle_ms)
            End("421 Nothing happened for too long");
        else
        {
            if (now >= m_ActiveAt + KeepRingMs)
                m_Ring.Release();
            ReadLines();
        }
    }
    CloseListener();
}

// waits for a moment, and runs what came
void Session::ReadLines()
{
    char part[1024];
    const ssize_t size = recv(m_Connection.Socket, part, sizeof(part), 0);
    if (size < 0 && errno == EAGAIN)
        return;
    if (size <= 0)
    {
        m_IsDone = true;
        return;
    }
    m_Input.append(part, size);
    for (size_t end; !m_IsDone && !m_Connection.IsEnded && (end = m_Input.find('\n')) != std::string::npos;)
    {
        const std::string line = m_Input.substr(0, end);
        m_Input.erase(0, end + 1);
        if (std::exchange(m_IsTooLong, false) || line.size() > MaxLineSize)
            Reply("500 That line is too long");
        else
            HandleLine(line);
    }
    if (m_Input.size() > MaxLineSize)
    {
        m_IsTooLong = true;
        m_Input.clear();
    }
    m_ActiveAt = NowMs();
}

void Session::HandleLine(const std::string& text)
{
    if (text.find('\0') != std::string::npos)
        return Reply("501 There is a zero in that line");
    const CommandLine line = ParseLine(text);
    const auto command = std::find_if(std::begin(Commands), std::end(Commands), [&](const Command& c) { return line.Name == c.Name; });
    const bool is_known = command != std::end(Commands);
    RunCommand(is_known ? command : nullptr, line);
    // these are only for the next command
    if (!is_known || (command->Flags & Command_KeepsRest) == 0)
        m_Rest = 0;
    if (!is_known || command->Run != &Session::Rnfr)
        m_RenameFrom.clear();
}

void Session::RunCommand(const Command* command, const CommandLine& line)
{
    const int flags = command != nullptr ? command->Flags : 0;
    if (!m_IsLoggedIn && (flags & Command_BeforeLogin) == 0)
        return Reply("530 Log in first");
    if (command == nullptr)
        return Reply("502 That command doesn't exist here");
    if ((flags & Command_Writes) != 0 && m_Shared.IsReadOnly)
        return Reply("550 The console only lets you read");
    if ((flags & Command_Writes) != 0 && line.Argument.empty())
        return Reply("501 The name is missing");
    if ((flags & Command_UsesData) != 0 && m_Listener < 0)
        return Reply("425 There is no port for the data yet");
    if (command->Reply != nullptr)
        return Reply(command->Reply);
    (this->*command->Run)(line.Argument);
    if ((flags & Command_UsesData) != 0)
        CloseListener();
}

void Session::Reply(const std::string& text)
{
    if (!SendAll(m_Connection.Socket, text + "\r\n"))
        m_IsDone = true;
}

void Session::End(const std::string& reply)
{
    Reply(reply);
    m_IsDone = true;
}

void Session::Sleep(u64 ms) const
{
    for (u64 slept = 0; slept < ms && !m_Connection.IsEnded; slept += WaitMs)
        svcSleepThread(WaitMs * 1000000ll);
}

// replies if there can't be such a path
bool Session::Resolve(const std::string& name, Path* out)
{
    if (MakePath(m_Root, m_Folder, name, out))
        return true;
    Reply("550 That name can't be used");
    return false;
}

// ---- the data connection

// all clients share the memory, but most of the time there are only a few
int Session::GetShare(int size) const
{
    const int clients = m_Shared.ClientCount;
    return clients <= 4 ? size : clients <= 8 ? size / 2 : size / 4;
}

bool Session::Listen(u16* port)
{
    CloseListener();
    m_Listener = socket(AF_INET, SOCK_STREAM, 0);
    // before the client connects, that's when both sides agree on how much can be on its way
    SetOption(m_Listener, SOL_SOCKET, SO_RCVBUF, GetShare(m_Shared.MaxSocketBuffer));
    SetOption(m_Listener, SOL_SOCKET, SO_SNDBUF, GetShare(m_Shared.MaxSocketBuffer));
    // a connection can be gone before accept, that must not wait for the next one then
    fcntl(m_Listener, F_SETFL, O_NONBLOCK);
    sockaddr_in address = m_OwnAddress;
    address.sin_port = 0;
    socklen_t size = sizeof(address);
    if (bind(m_Listener, (sockaddr*)&address, sizeof(address)) == 0 && listen(m_Listener, 4) == 0 && getsockname(m_Listener, (sockaddr*)&address, &size) == 0)
    {
        *port = ntohs(address.sin_port);
        return true;
    }
    CloseListener();
    Reply("425 Can't open a data connection");
    return false;
}

void Session::CloseListener()
{
    if (m_Listener >= 0)
        close(m_Listener);
    m_Listener = -1;
}

// waits for the client. if it doesn't come, reply with NoDataReply once nothing is open anymore
bool Session::OpenData()
{
    Reply("150 OK");
    const u64 end = NowMs() + ConnectMs;
    do
    {
        sockaddr_in address = {};
        socklen_t size = sizeof(address);
        const int data = accept(m_Listener, (sockaddr*)&address, &size);
        if (data >= 0 && address.sin_addr.s_addr == m_Connection.Address)
        {
            m_Data = data;
            fcntl(data, F_SETFL, 0); // it can be taken over from the listener
            SetTimeout(data, SO_RCVTIMEO);
            SetTimeout(data, SO_SNDTIMEO);
            SetOption(data, IPPROTO_TCP, TCP_NODELAY, 1);
            return true;
        }
        if (data >= 0)
            close(data); // someone else
        else if (errno != EAGAIN)
            break;
        pollfd wait = { m_Listener, POLLIN, 0 };
        poll(&wait, 1, WaitMs);
    }
    while (NowMs() < end && !ShouldStop());
    return false;
}

void Session::CloseData()
{
    close(m_Data);
    m_Data = -1;
}

// false if the connection is lost, or it should stop
bool Session::SendAll(int socket, std::string_view text)
{
    u64 moved_at = NowMs();
    while (!text.empty())
    {
        const ssize_t size = send(socket, text.data(), text.size(), 0);
        if (size > 0)
        {
            text.remove_prefix(size);
            moved_at = NowMs();
        }
        else if (errno != EAGAIN || NowMs() >= moved_at + StallMs || (socket == m_Data && ShouldStop()))
            break;
        // the client can also take only a little each time
        if (m_Connection.IsEnded)
            break;
    }
    return text.empty();
}

ssize_t Session::Receive(const Ring::Part& part) const
{
    const ssize_t size = recv(m_Data, part.Data, part.Size, 0);
    // the console's sockets don't return less than SO_RCVLOWAT here, even after the timeout
    return size < 0 && errno == EAGAIN ? recv(m_Data, part.Data, part.Size, MSG_DONTWAIT) : size;
}

// or recv returns for each packet. waiting for more takes too long if the client is slow. it never comes if the
// buffer is small, since the client can wait for room before that
void Session::WaitForMore(bool waits)
{
    if (const int buffer = GetShare(m_Shared.MaxSocketBuffer); buffer >= LargeBuffer)
        SetOption(m_Data, SOL_SOCKET, SO_RCVLOWAT, waits ? buffer / 8 : 1);
}

// and closes it. doing that while the client still sends would make it miss the reply
void Session::DropData()
{
    const Ring::Part memory = m_Ring.GetMemory();
    for (const u64 end = NowMs() + DropMs; NowMs() < end && !m_Connection.IsEnded;)
    {
        const ssize_t size = recv(m_Data, memory.Data, memory.Size, 0);
        if (size == 0 || (size < 0 && errno != EAGAIN))
            break;
    }
    CloseData();
}

// also if the control connection is lost. the command is answered after the transfer
bool Session::ShouldStop() const
{
    if (m_Connection.IsEnded)
        return true;
    char text[512];
    const ssize_t size = recv(m_Connection.Socket, text, sizeof(text), MSG_PEEK | MSG_DONTWAIT);
    if (size == 0 || (size < 0 && errno != EAGAIN))
        return true;
    return HasAbort(m_Input + std::string(text, std::max<ssize_t>(size, 0)));
}

// ---- files

bool Session::PrepareRing()
{
    if (m_Ring.Prepare(GetShare(MaxRingSize)))
        return true;
    Reply("451 The console doesn't have enough memory now");
    return false;
}

// true if it wasn't stopped before the end
bool Session::MoveData(const Path& path, bool is_upload, u64 size)
{
    ServerClient& shown = m_Connection.Shown;
    u64 speed_from = m_Ring.GetPosition(), moved_at = NowMs(), looked_at = moved_at, speed_at = moved_at, speed_ms = FirstSpeedMs;
    mutexLock(&m_Connection.Lock);
    shown.File = path.Shown;
    shown.IsUpload = is_upload;
    shown.Moved = speed_from;
    shown.Size = size;
    shown.Speed = 0;
    mutexUnlock(&m_Connection.Lock);
    bool is_complete = true, is_fast = false;
    for (Ring::Part part; m_Ring.Wait(&part);)
    {
        ssize_t count = 0;
        if (part.Size != 0)
        {
            // send only returns when all of it fits, and nothing can stop it before
            count = is_upload ? Receive(part) : send(m_Data, part.Data, is_fast ? part.Size : std::min(part.Size, SlowSendSize), 0);
            if (count == 0) // the client has sent everything
                break;
            if (count < 0 && errno != EAGAIN)
            {
                is_complete = false;
                break;
            }
        }
        const u64 now = NowMs();
        if (count > 0)
        {
            m_Ring.Advance(count);
            moved_at = now;
        }
        const u64 position = m_Ring.GetPosition();
        mutexLock(&m_Connection.Lock);
        shown.Moved = position;
        mutexUnlock(&m_Connection.Lock);
        if (now >= speed_at + speed_ms)
        {
            const u64 speed = (position - speed_from) * 1000 / (now - speed_at);
            speed_from = position;
            speed_at = now;
            speed_ms = SpeedMs;
            mutexLock(&m_Connection.Lock);
            shown.Speed = speed;
            mutexUnlock(&m_Connection.Lock);
            if (is_fast != (speed >= FastSpeed))
            {
                is_fast = !is_fast;
                if (is_upload)
                    WaitForMore(is_fast);
            }
        }
        // each look at the control connection is a call too
        if (now < looked_at + WaitMs)
            continue;
        looked_at = now;
        if (now >= moved_at + StallMs || ShouldStop())
        {
            is_complete = false;
            break;
        }
    }
    mutexLock(&m_Connection.Lock);
    shown.File.clear();
    mutexUnlock(&m_Connection.Lock);
    return is_complete;
}

static std::string GetTransferReply(Result rc, bool is_complete)
{
    if (R_FAILED(rc))
        return (IsCardFull(rc) ? "452 " : "451 ") + GetErrorText(rc);
    return is_complete ? "226 Done" : "426 It was stopped";
}

void Session::Retr(const std::string& argument)
{
    Path path;
    if (!Resolve(argument, &path))
        return;
    File file;
    s64 size;
    Result rc = file.Open(path, FsOpenMode_Read);
    if (R_SUCCEEDED(rc))
        rc = fsFileGetSize(&file.Fs, &size);
    if (R_FAILED(rc))
        return ReplyError(rc);
    if (m_Rest > size)
        return Reply("550 The file is shorter than that");
    if (!PrepareRing())
        return;
    m_Ring.StartReading(file.Fs, m_Rest, size);
    const bool is_open = OpenData();
    const bool is_complete = is_open && MoveData(path, false, size);
    rc = m_Ring.Finish();
    file.Close();
    if (R_FAILED(rc))
        Overlay_Log("can't read %s: 0x%x", path.Real, rc);
    if (!is_open)
        return Reply(NoDataReply);
    CloseData();
    // the file can get shorter meanwhile
    Reply(GetTransferReply(rc, is_complete && m_Ring.GetPosition() == (u64)size));
}

void Session::Store(const std::string& name, bool appends)
{
    Path path;
    if (!Resolve(name, &path) || !PrepareRing())
        return;
    // most files are new, and asking first what is there would be two more calls for each of them
    Result rc = fsFsCreateFile(g_SdCard, path.Real, 0, 0);
    const bool is_new = R_SUCCEEDED(rc);
    if (!is_new && rc != FsExists)
        return ReplyError(rc);
    File file;
    s64 size = 0;
    rc = file.Open(path, FsOpenMode_Write | FsOpenMode_Append);
    if (R_SUCCEEDED(rc) && !is_new && (appends || m_Rest != 0))
        rc = fsFileGetSize(&file.Fs, &size);
    const s64 position = appends ? size : m_Rest;
    std::string problem;
    if (!is_new && rc == FsNotFound)
        problem = "550 That's a folder";
    else if (R_FAILED(rc))
        problem = GetErrorReply(rc);
    else if (position > size)
        problem = "550 The file is shorter than that";
    else if (!OpenData())
        problem = NoDataReply;
    if (!problem.empty())
    {
        file.Close();
        if (is_new)
            fsFsDeleteFile(g_SdCard, path.Real);
        return Reply(problem);
    }

    // what was there stays until now
    if (!is_new && !appends)
        rc = fsFileSetSize(&file.Fs, position);
    bool is_complete = false;
    if (R_SUCCEEDED(rc))
    {
        m_Ring.StartWriting(file.Fs, position);
        is_complete = MoveData(path, true, 0);
        rc = m_Ring.Finish();
        // closing it wouldn't say if this fails
        if (R_SUCCEEDED(rc))
            rc = fsFileFlush(&file.Fs);
    }
    file.Close();
    // what came is kept, also after an error
    const Result commit = fsFsCommit(g_SdCard);
    if (R_SUCCEEDED(rc))
        rc = commit;
    if (R_FAILED(rc) && !IsCardFull(rc))
        Overlay_Log("can't write %s: 0x%x", path.Real, rc);
    if (R_SUCCEEDED(rc))
        CloseData();
    Reply(GetTransferReply(rc, is_complete));
    if (R_FAILED(rc))
        DropData();
}

void Session::Stor(const std::string& argument) { Store(argument, false); }
void Session::Appe(const std::string& argument) { Store(argument, true); }

// ---- lists

// of a folder, or only the first entry if there is none. false if it was stopped
bool Session::SendEntries(ListFormat format, const Path& path, FsDir* folder, ListBuffer& list, Result* error)
{
    const std::string parent = strcmp(path.Real, "/") == 0 ? "/" : std::string(path.Real) + '/';
    TimeZone zone;
    list.Size = 0;
    u64 sent_at = NowMs();
    const auto send = [&]
    {
        const bool ok = SendAll(m_Data, { list.Text, list.Size }) && !ShouldStop();
        list.Size = 0;
        sent_at = NowMs();
        return ok;
    };
    s64 count = 1;
    do
    {
        if (folder != nullptr)
            *error = fsDirRead(folder, &count, ListReadCount, list.Entries);
        for (s64 i = 0; R_SUCCEEDED(*error) && i < count; i++)
        {
            const FsDirectoryEntry& entry = list.Entries[i];
            u64 time = 0;
            if (format != ListFormat_Names && entry.type != FsDirEntryType_Dir)
            {
                char real[FS_MAX_PATH] = {};
                const std::string entry_path = folder != nullptr ? parent + entry.name : path.Real;
                if (entry_path.size() < sizeof(real))
                    time = GetLocalTime(strcpy(real, entry_path.c_str()));
            }
            const std::string line = FormatLine(format, entry, time, zone);
            memcpy(list.Text + list.Size, line.data(), line.size());
            list.Size += line.size();
            // asking for the times can take long in a large folder
            if ((list.Size >= ListSendSize || NowMs() >= sent_at + ListSendMs) && !send())
                return false;
        }
    }
    while (folder != nullptr && R_SUCCEEDED(*error) && count > 0);
    return send();
}

void Session::SendList(ListFormat format, const std::string& name)
{
    Path path;
    if (!Resolve(name, &path))
        return;
    const std::unique_ptr<ListBuffer> list(new (std::nothrow) ListBuffer);
    if (list == nullptr)
        return Reply("451 The console doesn't have enough memory now");
    FsDir folder;
    Result rc = fsFsOpenDirectory(g_SdCard, path.Real, FsDirOpenMode_ReadDirs | FsDirOpenMode_ReadFiles, &folder);
    const bool is_folder = R_SUCCEEDED(rc);
    if (rc == FsNotFound)
        rc = ReadEntry(path, &list->Entries[0]);
    if (R_FAILED(rc))
        return ReplyError(rc);
    if (!is_folder && format == ListFormat_Facts)
        return Reply("501 That isn't a folder");
    const bool is_open = OpenData();
    const bool is_complete = is_open && SendEntries(format, path, is_folder ? &folder : nullptr, *list, &rc);
    if (is_folder)
        fsDirClose(&folder);
    if (R_FAILED(rc))
        Overlay_Log("can't read %s: 0x%x", path.Real, rc);
    if (!is_open)
        return Reply(NoDataReply);
    CloseData();
    Reply(GetTransferReply(rc, is_complete));
}

// old clients send options for ls, like "-la folder"
static std::string SkipOptions(std::string name)
{
    while (name.starts_with('-'))
        name.erase(0, std::min(name.find(' '), name.size() - 1) + 1);
    return name;
}

void Session::List(const std::string& argument) { SendList(ListFormat_Unix, SkipOptions(argument)); }
void Session::Nlst(const std::string& argument) { SendList(ListFormat_Names, SkipOptions(argument)); }
void Session::Mlsd(const std::string& argument) { SendList(ListFormat_Facts, argument); }

// ---- the other commands

void Session::User(const std::string& argument)
{
    m_User = argument;
    Reply(m_IsLoggedIn ? "230 You're logged in" : "331 Now the password");
}

void Session::Pass(const std::string& argument)
{
    m_IsLoggedIn = m_IsLoggedIn || (m_User == m_Settings.User && argument == m_Settings.Password);
    if (m_IsLoggedIn)
        return Reply("230 You're logged in");
    Sleep(1000); // or many could be tried
    if (++m_WrongLogins == MaxWrongLogins)
        return End("421 That was wrong too often");
    Reply("530 The name or the password is wrong");
}

void Session::Quit(const std::string&) { End("221 Bye"); }

void Session::Opts(const std::string& argument)
{
    const std::string option = ToUpper(argument);
    Reply(option.starts_with("UTF8") || option.starts_with("MLST") ? "200 OK" : "501 There is no such option");
}

// files are always sent as they are
void Session::Type(const std::string& argument)
{
    const std::string type = ToUpper(argument.substr(0, argument.find(' ')));
    Reply(type == "A" || type == "I" || type == "L" ? "200 OK" : "504 There is no such type");
}

void Session::Mode(const std::string& argument) { Reply(ToUpper(argument) == "S" ? "200 OK" : "504 Only mode S works"); }
void Session::Stru(const std::string& argument) { Reply(ToUpper(argument) == "F" ? "200 OK" : "504 Only structure F works"); }

void Session::Pasv(const std::string&)
{
    u16 port;
    if (!Listen(&port))
        return;
    const u8* const ip = (const u8*)&m_OwnAddress.sin_addr.s_addr;
    std::string text = "227 Connect to (";
    for (int i = 0; i < 4; i++)
        text += std::to_string(ip[i]) + ',';
    Reply(text + std::to_string(port / 256) + ',' + std::to_string(port % 256) + ')');
}

void Session::Epsv(const std::string& argument)
{
    if (ToUpper(argument) == "ALL")
        return Reply("200 OK");
    if (!argument.empty() && argument != "1")
        return Reply("522 Only IPv4 works, use (1)");
    if (u16 port; Listen(&port))
        Reply("229 Connect to (|||" + std::to_string(port) + "|)");
}

void Session::Pwd(const std::string&) { Reply("257 " + Quote(m_Folder)); }

void Session::Cwd(const std::string& argument)
{
    Path path;
    if (!Resolve(argument, &path))
        return;
    FsDirEntryType type;
    const Result rc = GetType(path, &type);
    if (R_FAILED(rc))
        return ReplyError(rc);
    if (type != FsDirEntryType_Dir)
        return Reply("550 That isn't a folder");
    m_Folder = path.Shown;
    Reply("250 OK");
}

void Session::Cdup(const std::string&) { Cwd(".."); }

void Session::Mlst(const std::string& argument)
{
    Path path;
    if (!Resolve(argument, &path))
        return;
    FsDirectoryEntry entry;
    if (const Result rc = ReadEntry(path, &entry); R_FAILED(rc))
        return ReplyError(rc);
    TimeZone zone;
    const u64 utc = entry.type != FsDirEntryType_Dir ? zone.GetUtc(GetLocalTime(path.Real)) : 0;
    Reply("250-It has this:\r\n " + FormatFacts(entry, utc) + ' ' + path.Shown + "\r\n250 End");
}

void Session::Size(const std::string& argument)
{
    Path path;
    if (!Resolve(argument, &path))
        return;
    File file;
    s64 size;
    Result rc = file.Open(path, FsOpenMode_Read);
    if (R_SUCCEEDED(rc))
        rc = fsFileGetSize(&file.Fs, &size);
    if (R_FAILED(rc))
        return ReplyError(rc);
    Reply("213 " + std::to_string(size));
}

void Session::Mdtm(const std::string& argument)
{
    Path path;
    if (!Resolve(argument, &path))
        return;
    TimeZone zone;
    const u64 utc = zone.GetUtc(GetLocalTime(path.Real));
    Reply(utc != 0 ? "213 " + FormatTime(utc) : "550 The time isn't known");
}

void Session::Rest(const std::string& argument)
{
    const char* const end = argument.data() + argument.size();
    s64 position;
    const auto [last, error] = std::from_chars(argument.data(), end, position);
    if (error != std::errc() || last != end || position < 0)
        return Reply("501 That isn't a position");
    m_Rest = position;
    Reply("350 OK");
}

// after something was changed
void Session::Change(Result rc, const std::string& reply)
{
    if (R_SUCCEEDED(rc))
        rc = fsFsCommit(g_SdCard);
    if (R_FAILED(rc))
        return ReplyError(rc);
    Reply(reply);
}

void Session::Dele(const std::string& argument)
{
    if (Path path; Resolve(argument, &path))
        Change(fsFsDeleteFile(g_SdCard, path.Real), "250 It's gone");
}

void Session::Mkd(const std::string& argument)
{
    if (Path path; Resolve(argument, &path))
        Change(fsFsCreateDirectory(g_SdCard, path.Real), "257 " + Quote(path.Shown));
}

void Session::Rmd(const std::string& argument)
{
    Path path;
    if (!Resolve(argument, &path))
        return;
    if (path.Shown == "/")
        return Reply("550 This folder has to stay");
    Change(fsFsDeleteDirectory(g_SdCard, path.Real), "250 It's gone");
}

void Session::Rnfr(const std::string& argument)
{
    m_RenameFrom.clear();
    Path path;
    if (!Resolve(argument, &path))
        return;
    if (path.Shown == "/")
        return Reply("550 This folder has to stay");
    if (const Result rc = GetType(path, &m_RenameType); R_FAILED(rc))
        return ReplyError(rc);
    m_RenameFrom = path.Shown;
    Reply("350 Now the new name");
}

void Session::Rnto(const std::string& argument)
{
    if (m_RenameFrom.empty())
        return Reply("503 There is nothing to rename yet");
    Path from, to;
    MakePath(m_Root, "/", m_RenameFrom, &from);
    if (!Resolve(argument, &to))
        return;
    const auto rename = m_RenameType == FsDirEntryType_Dir ? fsFsRenameDirectory : fsFsRenameFile;
    Change(rename(g_SdCard, from.Real, to.Real), "250 It's moved");
}

// during a transfer, this only runs after it was stopped
void Session::Abor(const std::string&)
{
    CloseListener();
    Reply("226 Nothing moves now");
}

void Session_Run(Connection& connection, const ServerSettings& settings, const SharedState& shared)
{
    SetTimeout(connection.Socket, SO_RCVTIMEO);
    SetTimeout(connection.Socket, SO_SNDTIMEO);
    SetOption(connection.Socket, IPPROTO_TCP, TCP_NODELAY, 1);
    SetOption(connection.Socket, SOL_SOCKET, SO_OOBINLINE, 1);
    SetOption(connection.Socket, SOL_SOCKET, SO_KEEPALIVE, 1);
    SetOption(connection.Socket, IPPROTO_TCP, TCP_KEEPIDLE, 60);
    SetOption(connection.Socket, IPPROTO_TCP, TCP_KEEPINTVL, 10);
    SetOption(connection.Socket, IPPROTO_TCP, TCP_KEEPCNT, 6);
    Session(connection, settings, shared).Run();
}
