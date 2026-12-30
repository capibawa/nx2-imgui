// connects to the ftp server like a client on a pc. the sd card is a folder

#include "../../check.h"
#include "../../../plugins/ftp/server.h"
#include "nx2-imgui/overlay.h"
#include <algorithm>
#include <arpa/inet.h>
#include <ctype.h>
#include <netinet/in.h>
#include <poll.h>
#include <memory>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <thread>

static Mutex       g_LogLock;
static std::string g_Log;

static std::atomic<bool> g_HasRoom = true;
bool Heap_HasRoom(size_t) { return g_HasRoom; }
bool Overlay_OpenSdCard() { return true; }
void Overlay_Log(const char* fmt, ...)
{
    char line[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    mutexLock(&g_LogLock);
    g_Log += std::string(line) + '\n';
    mutexUnlock(&g_LogLock);
}

static int CountLogged(const char* text)
{
    mutexLock(&g_LogLock);
    int count = 0;
    for (size_t at = g_Log.find(text); at != std::string::npos; at = g_Log.find(text, at + 1))
        count++;
    mutexUnlock(&g_LogLock);
    return count;
}

static void SkipMs(u64 ms) { g_Console.ExtraNs += ms * 1000000; }

static ServerSettings g_Settings;

template<typename F> static bool WaitFor(F&& is_done)
{
    for (int i = 0; i < 1000 && !is_done(); i++)
        usleep(10000);
    return is_done();
}
static bool IsOn() { return Server_GetStatus().State == ServerState_On; }
static size_t CountClients() { return Server_GetStatus().Clients.size(); }

static int Connect(int port, const char* from = "127.0.0.1")
{
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    const timeval wait = { 10, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof(wait));
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = inet_addr(from);
    bind(fd, (sockaddr*)&address, sizeof(address));
    address.sin_addr.s_addr = inet_addr("127.0.0.1");
    address.sin_port = htons(port);
    if (connect(fd, (sockaddr*)&address, sizeof(address)) == 0)
        return fd;
    close(fd);
    return -1;
}

static std::string ReadAll(int fd)
{
    std::string all;
    char part[4096];
    for (ssize_t size; (size = recv(fd, part, sizeof(part), 0)) > 0;)
        all.append(part, size);
    return all;
}

struct TestClient
{
    int Control;

    explicit TestClient(bool logs_in = true) : Control(Connect(g_Settings.Port))
    {
        Greeting = Read();
        if (logs_in)
        {
            Ask("USER " + g_Settings.User);
            Ask("PASS " + g_Settings.Password);
        }
    }
    ~TestClient() { close(Control); }
    TestClient(const TestClient&) = delete;

    std::string Greeting;

    // the last line of a reply, empty if the connection ended
    std::string Read()
    {
        std::string line;
        char c;
        while (recv(Control, &c, 1, 0) == 1)
        {
            line += c;
            if (c != '\n')
                continue;
            if (line.size() > 3 && isdigit(line[0]) && line[3] == ' ')
                return line;
            Extra += line;
            line.clear();
        }
        return "";
    }
    std::string Extra; // the lines before it
    // again if the server only started to wait after it
    std::string ReadAfter(u64 ms)
    {
        for (int i = 0; i < 10; i++)
        {
            SkipMs(ms);
            pollfd wait = { Control, POLLIN, 0 };
            if (poll(&wait, 1, 1000) > 0)
                break;
        }
        return Read();
    }

    void Send(const std::string& text) const { (void)!send(Control, text.data(), text.size(), 0); }
    std::string Ask(const std::string& command)
    {
        Extra.clear();
        Send(command + "\r\n");
        return Read();
    }
    bool Gets(const std::string& command, const char* code) { return Ask(command).starts_with(code); }

    int OpenData(const char* from = "127.0.0.1")
    {
        const std::string reply = Ask("EPSV");
        const size_t at = reply.find("|||");
        return at != std::string::npos ? Connect(atoi(reply.c_str() + at + 3), from) : -1;
    }
    std::string Get(const std::string& command)
    {
        const int data = OpenData();
        const bool ok = Gets(command, "150");
        const std::string all = ok ? ReadAll(data) : "";
        close(data);
        return !ok ? "refused" : Read().starts_with("226") ? all : "failed";
    }
    std::string Put(const std::string& command, const std::string& text)
    {
        const int data = OpenData();
        std::string reply = Ask(command);
        if (reply.starts_with("150"))
        {
            (void)!send(data, text.data(), text.size(), 0);
            shutdown(data, SHUT_WR);
            reply = Read();
        }
        close(data);
        return reply;
    }
};

static std::string ReadFile(const std::string& path)
{
    std::string text;
    FILE* f = fopen((g_Console.SdCard + path).c_str(), "rb");
    if (f == nullptr)
        return "missing";
    char part[4096];
    for (size_t size; (size = fread(part, 1, sizeof(part), f)) > 0;)
        text.append(part, size);
    fclose(f);
    return text;
}

static void WriteFile(const std::string& path, const std::string& text)
{
    FILE* f = fopen((g_Console.SdCard + path).c_str(), "wb");
    fwrite(text.data(), 1, text.size(), f);
    fclose(f);
}

static bool Contains(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

static void Set(const ServerSettings& settings)
{
    g_Settings = settings;
    Server_Set(settings, true);
}

static int FindFreePort()
{
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof(address);
    bind(fd, (sockaddr*)&address, sizeof(address));
    getsockname(fd, (sockaddr*)&address, &size);
    close(fd);
    return ntohs(address.sin_port);
}

static void TestLogin()
{
    TestClient client(false);
    Check(client.Greeting.starts_with("220"), "it answers");
    Check(client.Gets("PWD", "530") && client.Gets("RETR in/file", "530") && client.Gets("EPSV", "530") && client.Gets("DELE in/file", "530"), "nothing works without the login");
    Check(client.Gets("FEAT", "211") && Contains(client.Extra, "MLST") && client.Gets("SYST", "215"), "but it says what it can do");
    client.Ask("USER nobody");
    const std::string wrong_user = client.Ask("PASS secret 1");
    client.Ask("USER me");
    const std::string wrong_password = client.Ask("PASS secret");
    Check(wrong_user.starts_with("530") && wrong_user == wrong_password, "it doesn't say if the name or the password is wrong");
    Check(client.Gets("USER me", "331") && client.Gets("PASS secret 1", "230") && client.Gets("PWD", "257"), "a password can have spaces");

    TestClient other(false);
    for (int i = 0; i < 2; i++)
        other.Ask("PASS x");
    Check(other.Gets("PASS x", "421") && other.Read().empty(), "after three wrong ones it's disconnected");
}

static void TestFiles()
{
    TestClient client;
    WriteFile("/shared/in/file", "0123456789");
    Check(client.Get("RETR in/file") == "0123456789", "a file can be downloaded");
    Check(client.Gets("REST 6", "350") && client.Gets("TYPE I", "200") && client.Get("RETR in/file") == "6789", "or the rest of it");
    client.Ask("REST 11");
    Check(client.Get("RETR in/file") == "refused", "but not more than there is");
    Check(client.Get("RETR in/file") == "0123456789", "the position only counts once");
    client.Ask("REST 3");
    client.Ask("PWD");
    Check(client.Get("RETR in/file") == "0123456789", "and only for the next transfer");
    Check(client.Gets("REST x", "501") && client.Gets("REST -1", "501") && client.Gets("REST 99999999999999999999", "501"), "it has to be a number");
    Check(client.Get("RETR in") == "refused" && client.Get("RETR nope") == "refused", "folders and files that aren't there can't be downloaded");

    std::string large(3000000, 0);
    for (size_t i = 0; i < large.size(); i++)
        large[i] = i * 7 + i / 1000;
    Check(client.Put("STOR large", large).starts_with("226") && ReadFile("/shared/large") == large, "a large file can be uploaded");
    Check(client.Get("RETR large") == large, "and downloaded");
    Check(client.Put("STOR large", "small").starts_with("226") && ReadFile("/shared/large") == "small", "a new one replaces it");
    client.Ask("REST 2");
    Check(client.Put("STOR large", "iles").starts_with("226") && ReadFile("/shared/large") == "smiles", "an upload can go on");
    Check(client.Put("APPE large", "!").starts_with("226") && ReadFile("/shared/large") == "smiles!", "something can be added");
    Check(client.Put("APPE new", "a").starts_with("226") && ReadFile("/shared/new") == "a", "also to a file that isn't there");
    Check(client.Put("STOR empty", "").starts_with("226") && ReadFile("/shared/empty").empty(), "a file can be empty");
    Check(client.Put("STOR in", "x").starts_with("550") && client.Put("STOR nope/x", "x").starts_with("550"), "a folder isn't replaced");
    Check(client.Put("STOR a:b", "x").starts_with("550 That name"), "it says if the sd card can't have such a name");

    client.Ask("EPSV");
    client.Send("STOR large\r\n");
    client.Read();
    Check(client.ReadAfter(31000).starts_with("425") && ReadFile("/shared/large") == "smiles!", "the old file stays if the data never comes");
    client.Ask("EPSV");
    client.Send("STOR never\r\n");
    client.Read();
    Check(client.ReadAfter(31000).starts_with("425") && ReadFile("/shared/never") == "missing", "and a new one isn't left behind");

    const int other = client.OpenData("127.0.0.2");
    client.Send("RETR in/file\r\n");
    client.Read();
    const std::string stolen = ReadAll(other);
    close(other);
    Check(stolen.empty() && client.ReadAfter(31000).starts_with("425"), "nobody else can take the data");

    Check(client.Gets("SIZE in/file", "213 10") && client.Gets("SIZE in", "550") && client.Gets("MDTM in", "550"), "a file has a size and a time");
    const timespec noon[] = { { 1798113600, 0 }, { 1798113600, 0 } }; // 2026-12-24 12:00, the sd card has local times
    utimensat(AT_FDCWD, (g_Console.SdCard + "/shared/in/file").c_str(), noon, 0);
    Check(client.Gets("MDTM in/file", "213 20261224140000") && Contains(client.Get("MLSD in"), ";modify=20261224140000; file\r\n") && Contains(client.Get("LIST in"), " Dec 24  2026 file\r\n"), "that doesn't depend on the time zone");
    Check(client.Gets("MKD a \"b\"", "257 \"/a \"\"b\"\"\"") && client.Gets("CWD a \"b\"", "250") && client.Gets("PWD", "257 \"/a \"\"b\"\"\"") && client.Gets("CDUP", "250"), "folders");
    Check(client.Gets("RNFR new", "350") && client.Gets("RNTO a \"b\"/moved", "250") && ReadFile("/shared/a \"b\"/moved") == "a" && ReadFile("/shared/new") == "missing", "a file can be moved");
    Check(client.Gets("RNFR a \"b\"", "350") && client.Gets("RNTO c", "250") && client.Gets("RNFR c", "350") && client.Gets("RNTO a \"b\"", "250") && ReadFile("/shared/a \"b\"/moved") == "a", "or a folder");
    client.Ask("RNFR in/file");
    Check(client.Gets("RNTO large", "550") && ReadFile("/shared/large") == "smiles!", "but not over another one");
    client.Ask("RNFR in/file");
    client.Ask("PWD");
    Check(client.Gets("RNTO x", "503"), "both parts have to come together");
    Check(client.Gets("RMD a \"b\"", "550") && client.Gets("DELE a \"b\"/moved", "250") && client.Gets("RMD a \"b\"", "250") && client.Gets("DELE in", "550"), "only an empty folder is deleted");

    Check(client.Put("STOR \xE6\x97\xA5\xE6\x9C\xAC \xC3\xA9", "u").starts_with("226") && Contains(client.Get("NLST"), "\xE6\x97\xA5\xE6\x9C\xAC \xC3\xA9\r\n") && client.Gets("DELE \xE6\x97\xA5\xE6\x9C\xAC \xC3\xA9", "250"), "names can have any letters");
    const std::string list = client.Get("LIST -la"), facts = client.Get("MLSD");
    Check(Contains(list, "drwxr-xr-x 1 ftp ftp 0 Jan  1  1980 in\r\n") && Contains(list, "-rw-r--r-- 1 ftp ftp 7 ") && Contains(list, " large\r\n"), "a list for old clients");
    Check(Contains(facts, "type=dir; in\r\n") && Contains(facts, "type=file;size=7;modify=20") && Contains(facts, "; large\r\n"), "and one for new ones");
    Check(client.Get("NLST -a in") == "file\r\n" && client.Get("NLST in") == "file\r\n" && Contains(client.Get("LIST in/file"), " file\r\n"), "of another folder, or of one file");
    Check(client.Gets("MLST in/file", "250") && Contains(client.Extra, "type=file;size=10;modify=") && Contains(client.Extra, "; /in/file\r\n"), "facts of one file");
    for (int i = 0; i < 300; i++)
        WriteFile("/shared/in/many " + std::to_string(i), "");
    const std::string many = client.Get("NLST in");
    Check(std::count(many.begin(), many.end(), '\n') == 301, "a long list");

    const std::string address = client.Ask("PASV");
    int ip[4], port[2];
    Check(sscanf(strchr(address.c_str(), '('), "(%d,%d,%d,%d,%d,%d)", ip, ip + 1, ip + 2, ip + 3, port, port + 1) == 6 && ip[0] == 127 && ip[3] == 1, "the old passive mode has the address");
    const int data = Connect(port[0] * 256 + port[1]);
    client.Send("RETR in/file\r\n");
    Check(ReadAll(data) == "0123456789", "and works");
    close(data);
    client.Read();
    client.Read();
    Check(client.Gets("PORT 127,0,0,1,1,1", "502") && client.Gets("AUTH TLS", "502") && client.Gets("NONSENSE", "502") && client.Gets("", "502"), "it says what it can't do");
    Check(client.Gets("CWD " + std::string(3000, 'a'), "500") && client.Gets("CWD " + std::string(900, 'a'), "550") && client.Gets("PWD", "257 \"/\""), "a line that is too long does nothing");
    Check(client.Gets("QUIT", "221") && client.Read().empty(), "bye");
}

static void TestFolder()
{
    WriteFile("/secret", "secret");
    TestClient client;
    Check(client.Gets("CWD ../..", "250") && client.Gets("PWD", "257 \"/\""), "the folder can't be left");
    Check(client.Get("RETR ../secret") == "refused" && client.Get("RETR /../secret") == "refused" && client.Get("RETR in/../../secret") == "refused" && client.Get("RETR ..\\secret") == "refused", "and nothing outside can be read");
    Check(client.Put("STOR ../new", "x").starts_with("226") && ReadFile("/new") == "missing" && ReadFile("/shared/new") == "x", "or written");
    client.Ask("RNFR new");
    Check(client.Gets("RNTO ../../moved", "250") && ReadFile("/moved") == "missing", "or moved there");
    client.Ask("DELE moved");
    Check(client.Gets("RMD /", "550") && client.Gets("RMD in/..", "550") && client.Gets("RNFR /", "550"), "the folder itself stays");
    const std::string end(1, '\0');
    Check(client.Gets("CWD .." + end, "501") && client.Gets("RMD /" + end, "501") && client.Gets("NLST /.." + end, "501"), "also if a path ends too early");
}

static void TestReadOnly()
{
    TestClient client;
    ServerSettings settings = g_Settings;
    settings.IsReadOnly = true;
    Set(settings);
    bool ok = true;
    for (const char* command : { "STOR x", "APPE in/file", "DELE in/file", "MKD x", "XMKD x", "RMD in", "XRMD in", "RNFR in/file", "RNTO x" })
        ok = ok && client.Gets(command, "550");
    Check(ok && client.Get("RETR in/file") == "0123456789" && ReadFile("/shared/x") == "missing", "read-only works at once, without a new connection");
    settings.IsReadOnly = false;
    Set(settings);
    Check(client.Put("STOR x", "x").starts_with("226") && client.Gets("DELE x", "250"), "and can be turned off");
}

static void TestLimits()
{
    ServerSettings settings = g_Settings;
    WaitFor([] { return CountClients() == 0; });
    {
        // like a client that keeps one connection to browse, and copies with all others at once
        std::vector<std::unique_ptr<TestClient>> clients;
        while (clients.size() < MaxServerClients)
            clients.push_back(std::make_unique<TestClient>());
        const std::string part(1500000, 'x');
        std::vector<int> data;
        for (size_t i = 1; i < clients.size(); i++)
        {
            data.push_back(clients[i]->OpenData());
            clients[i]->Send("STOR part " + std::to_string(i) + "\r\n");
        }
        bool ok = true;
        for (size_t i = 1; i < clients.size(); i++)
            ok = clients[i]->Read().starts_with("150") && ok;
        Check(ok && clients[0]->Gets("NOOP", "200"), "many files can be copied at once");
        for (size_t i = 1; i < clients.size(); i++)
        {
            ok = send(data[i - 1], part.data(), part.size(), 0) == (ssize_t)part.size() && ok;
            close(data[i - 1]);
            const std::string name = "part " + std::to_string(i);
            ok = clients[i]->Read().starts_with("226") && ReadFile("/shared/" + name) == part && clients[i]->Gets("DELE " + name, "250") && ok;
        }
        Check(ok, "and all of them arrive");
        TestClient other(false);
        Check(other.Greeting.starts_with("421") && CountClients() == MaxServerClients, "there can't be more clients than that");
        clients[1]->Ask("QUIT");
        clients.erase(clients.begin() + 2); // without a word
        WaitFor([] { return CountClients() == MaxServerClients - 2; });
        TestClient third, fourth;
        Check(third.Gets("PWD", "257") && fourth.Gets("PWD", "257"), "one that leaves makes room");
    }
    WaitFor([] { return CountClients() == 0; });
    TestClient first, fourth;
    const ServerStatus status = Server_GetStatus();
    Check(status.Clients.size() == 2 && status.Clients[0].Address == "127.0.0.1" && status.Clients[0].Id != status.Clients[1].Id, "the menu sees them");
    // the places are reused, so the newest one can be the first
    Server_Disconnect(std::max(status.Clients[0].Id, status.Clients[1].Id));
    Check(fourth.Read().starts_with("421") && fourth.Read().empty() && first.Gets("PWD", "257"), "and can end one of them");

    SkipMs(4 * 60000);
    Check(first.Gets("NOOP", "200"), "a client can be idle for a while");
    Check(first.ReadAfter(6 * 60000).starts_with("421") && first.Read().empty(), "but not longer than allowed");
    settings.IdleMinutes = 0;
    Set(settings);
    TestClient idle, stranger(false);
    Check(stranger.ReadAfter(1000 * 60000).starts_with("421") && idle.Gets("NOOP", "200"), "or forever, if it's logged in");
    TestClient busy(false);
    SkipMs(40000);
    const bool is_allowed = busy.Gets("SYST", "215");
    SkipMs(25000);
    Check(is_allowed && busy.Read().starts_with("421"), "one that never logs in has to go, whatever it sends");
    settings.IdleMinutes = 5;
    Set(settings);
}

static void TestTransfers()
{
    TestClient client;
    int data = client.OpenData();
    client.Ask("STOR moving");
    const std::string part(700000, 'x');
    (void)!send(data, part.data(), part.size(), 0);
    Check(WaitFor([] { const ServerStatus s = Server_GetStatus(); return s.Clients.size() == 1 && s.Clients[0].Moved == 700000; }), "the menu sees how much has moved");
    ServerClient shown = Server_GetStatus().Clients[0];
    Check(shown.File == "/moving" && shown.IsUpload && shown.Size == 0 && WaitFor([] { return Server_GetStatus().Clients[0].Speed > 0; }), "what it is, and how fast");
    Check(WaitFor([] { return Server_GetStatus().Clients[0].Speed == 0; }), "or that nothing moves");
    Check(client.ReadAfter(61000).starts_with("426") && ReadFile("/shared/moving") == part, "one that stops is given up, but what came is kept");
    close(data);
    Check(Server_GetStatus().Clients[0].File.empty(), "then nothing is shown");

    // larger than what the sockets hold
    WriteFile("/shared/huge", std::string(30000000, 'y'));
    data = client.OpenData();
    client.Ask("RETR huge");
    // Moved is still that of the last transfer until this one starts
    WaitFor([] { return !Server_GetStatus().Clients[0].File.empty(); });
    shown = Server_GetStatus().Clients[0];
    Check(shown.File == "/huge" && !shown.IsUpload && shown.Size == 30000000, "a download has a size");
    // like ftp clients on unix do
    (void)!send(client.Control, "\xFF\xF4\xFF", 3, MSG_OOB);
    client.Send("\xF2" "ABOR\r\n");
    Check(client.Read().starts_with("426") && client.Read().starts_with("226") && client.Gets("PWD", "257"), "it can be stopped, although the client doesn't close it");
    close(data);
    data = client.OpenData();
    client.Ask("RETR huge");
    close(data);
    Check(client.Read().starts_with("426") && client.Gets("PWD", "257"), "or by closing it");

    g_Console.WriteError = MAKERESULT(2, 39);
    Check(client.Put("STOR moving", part).starts_with("452") && client.Gets("PWD", "257") && CountLogged("can't write") == 0, "it says if the sd card is full");
    data = client.OpenData();
    client.Ask("STOR moving");
    const std::string more(8000000, 'x');
    const bool is_sent = send(data, more.data(), more.size(), 0) == (ssize_t)more.size();
    Check(is_sent && client.Read().starts_with("452"), "also to a client that only reads the reply after it has sent more");
    close(data);
    g_Console.WriteError = MAKERESULT(2, 1000);
    Check(client.Put("STOR moving", part).starts_with("451") && CountLogged("can't write /shared/moving: 0x7d002") == 1, "or what else is wrong with it");
    g_Console.WriteError = 0;

    WriteFile("/shared/kept", "old");
    // it keeps the memory for the next file, but not for long
    SkipMs(3000);
    WaitFor([] { return g_Console.Threads == 2; });
    g_Console.ThreadError = 1;
    Check(client.Put("STOR kept", "new").starts_with("451") && client.Get("RETR kept") == "refused" && client.Gets("PWD", "257"), "without enough memory nothing moves");
    g_Console.ThreadError = 0;
    g_HasRoom = false;
    Check(client.Put("STOR kept", "new").starts_with("451") && client.Get("RETR kept") == "refused", "nor if the menu would have too little");
    g_HasRoom = true;
    Check(ReadFile("/shared/kept") == "old" && client.Get("RETR kept") == "old", "and the old file stays");

    g_Console.WriteWaitMs = 20;
    TestClient others[3];
    int uploads[4];
    TestClient* const all[] = { &client, &others[0], &others[1], &others[2] };
    for (int i = 0; i < 4; i++)
    {
        uploads[i] = all[i]->OpenData();
        all[i]->Ask("STOR together " + std::to_string(i));
    }
    for (int k = 0; k < 4; k++)
        for (int i = 0; i < 4; i++)
        {
            const std::string text(500000, 'a' + i + k);
            (void)!send(uploads[i], text.data(), text.size(), 0);
        }
    bool ok = true;
    for (int i = 0; i < 4; i++)
    {
        close(uploads[i]);
        ok = ok && all[i]->Read().starts_with("226");
        std::string text;
        for (int k = 0; k < 4; k++)
            text += std::string(500000, 'a' + i + k);
        ok = ok && ReadFile("/shared/together " + std::to_string(i)) == text;
    }
    g_Console.WriteWaitMs = 0;
    Check(ok, "four clients can upload at once");
}

static std::string MakeText(size_t size)
{
    std::string text(size, 0);
    for (size_t i = 0; i < size; i++)
        text[i] = i * 7 + i / 1000;
    return text;
}

// the server moves files in pieces of up to 1 MB
static void TestPieces()
{
    WaitFor([] { return CountClients() == 0; });
    TestClient client;
    bool ok = true;
    for (const size_t size : { 0x200000, 0x200001, 0x2FEFFF, 5000001 })
    {
        const std::string text = MakeText(size);
        ok = ok && client.Put("STOR pieces", text).starts_with("226") && ReadFile("/shared/pieces") == text && client.Get("RETR pieces") == text;
        client.Ask("REST 4099");
        ok = ok && client.Get("RETR pieces") == text.substr(4099);
        client.Ask("REST 4099");
        ok = ok && client.Put("STOR pieces", text).starts_with("226") && ReadFile("/shared/pieces") == text.substr(0, 4099) + text;
    }
    Check(ok, "files of any size arrive as they are");

    for (int i = 0; i < 200; i++)
    {
        const std::string name = "small " + std::to_string(i), text = MakeText(i * 50);
        ok = ok && client.Put("STOR " + name, text).starts_with("226") && client.Get("RETR " + name) == text && client.Gets("DELE " + name, "250");
    }
    Check(ok && g_Console.Threads == 3, "many small files, one after another");
    SkipMs(3000);
    Check(WaitFor([] { return g_Console.Threads == 2; }) && client.Get("RETR in/file") == "0123456789", "what they need is only kept for a moment");

    int data = client.OpenData();
    client.Ask("STOR pieces");
    (void)!send(data, "slow", 4, 0);
    ok = WaitFor([] { return Server_GetStatus().Clients[0].Moved == 4; });
    (void)!send(data, "ly", 2, 0);
    ok = ok && WaitFor([] { return Server_GetStatus().Clients[0].Moved == 6; });
    close(data);
    Check(ok && client.Read().starts_with("226") && ReadFile("/shared/pieces") == "slowly", "a client can take its time");

    const std::string large = MakeText(12000000);
    WriteFile("/shared/large", large);
    data = client.OpenData();
    client.Ask("RETR large");
    ok = truncate((g_Console.SdCard + "/shared/large").c_str(), 11000000) == 0 && ReadAll(data) == large.substr(0, 11000000);
    close(data);
    Check(ok && client.Read().starts_with("426"), "a file that gets shorter meanwhile isn't complete");
    data = client.OpenData();
    client.Ask("RETR large");
    g_Console.ReadError = MAKERESULT(2, 1000);
    ReadAll(data);
    close(data);
    Check(client.Read().starts_with("451") && client.Get("RETR large") != large, "nor one that can't be read");
    g_Console.ReadError = 0;

    const timespec summer[] = { { SummerEnd - 60, 0 }, { SummerEnd - 60, 0 } }, winter[] = { { SummerEnd, 0 }, { SummerEnd, 0 } };
    mkdir((g_Console.SdCard + "/shared/times").c_str(), 0700);
    for (int i = 0; i < 20; i++)
    {
        const std::string name = "/shared/times/" + std::to_string(i);
        WriteFile(name, "");
        utimensat(AT_FDCWD, (g_Console.SdCard + name).c_str(), i == 0 ? summer : winter, 0);
    }
    g_Console.TimeCalls = 0;
    const std::string facts = client.Get("MLSD times");
    Check(Contains(facts, "modify=20261025015900; 0\r\n") && Contains(facts, "modify=20261025030000; 1\r\n") && Contains(facts, "modify=20261025030000; 19\r\n") && g_Console.TimeCalls <= 3, "times before and after the clock was changed");
    Check(client.Gets("MDTM times/1", "213 20261025030000") && client.Gets("MLST times/1", "250") && WaitFor([] { return g_Console.OpenTimes == 0; }), "other programs can use the clock in between");
    g_Console.TimeError = 1;
    Check(Contains(client.Get("MLSD times"), "type=file;size=0; 1\r\n") && client.Gets("MDTM times/1", "550"), "without the clock, files have no times");
    g_Console.TimeError = 0;
    Check(client.Gets("MDTM times/1", "213 20261025030000"), "and they are back once it works");

    // the card takes longer than a wait for the network
    g_Console.WriteWaitMs = 600;
    data = client.OpenData();
    client.Ask("STOR pieces");
    const timeval wait = { 0, 100000 };
    setsockopt(data, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof(wait));
    (void)!send(data, large.data(), large.size(), 0);
    WaitFor([] { return Server_GetStatus().Clients[0].Moved >= 0x100000; });
    Server_Disconnect(Server_GetStatus().Clients[0].Id);
    ok = client.Read().starts_with("426") && client.Read().starts_with("421") && g_Console.OpenFiles == 0;
    g_Console.WriteWaitMs = 0;
    const std::string kept = ReadFile("/shared/pieces");
    Check(ok && kept.size() >= 0x100000 && large.starts_with(kept), "a client can be ended while the sd card is slow");
    close(data);

    TestClient slow;
    data = slow.OpenData();
    slow.Ask("STOR pieces");
    const u64 start = armGetSystemTick();
    Server_Disconnect(Server_GetStatus().Clients.back().Id);
    pollfd reply = { slow.Control, POLLIN, 0 };
    while (poll(&reply, 1, 50) == 0)
        (void)!send(data, "x", 1, 0);
    Check(slow.Read().starts_with("426") && armGetSystemTick() - start < 1000000000, "or while the client sends a little all the time");
    close(data);
}

static void TestTurningOff()
{
    // it takes much longer to download than to turn it off
    const std::string endless = g_Console.SdCard + "/shared/endless";
    WriteFile("/shared/endless", "");
    Check(truncate(endless.c_str(), 1000000000000) == 0, "there is a file for it");
    TestClient idle, busy, stuck;
    const int data = busy.OpenData(), stuck_data = stuck.OpenData();
    busy.Ask("RETR endless");
    stuck.Ask("RETR endless");
    std::thread reader([&] { char part[0x10000]; while (recv(data, part, sizeof(part), 0) > 0); });
    WaitFor([] { return Server_GetStatus().Clients[1].Moved > 100000000; });
    const u64 start = armGetSystemTick();
    Server_Set(g_Settings, false);
    Check(Server_GetStatus().State == ServerState_Off && Server_GetStatus().Clients.empty(), "the menu shows at once that it's off");
    Check(WaitFor([] { return g_Console.Threads == 1; }) && armGetSystemTick() - start < 3000000000, "turning it off takes a moment, even during transfers");
    reader.join();
    Check(idle.Read().starts_with("421") && idle.Read().empty() && Connect(g_Settings.Port) < 0, "then nobody is connected");
    Check(g_Console.OpenFiles == 0, "and nothing stays open");
    close(data);
    close(stuck_data);
    unlink(endless.c_str());

    Set(g_Settings);
    Check(WaitFor(IsOn) && TestClient().Gets("PWD", "257"), "it can be turned on again");
    TestClient connected; // so that there is one to end
    for (int i = 0; i < 20; i++)
        Server_Set(g_Settings, i % 2 != 0);
    Check(WaitFor(IsOn) && TestClient().Gets("PWD", "257"), "and off and on quickly");
}

// like sleep does
static void BreakListener()
{
    for (int fd = 0; fd < 1000; fd++)
    {
        int listens = 0;
        sockaddr_in address = {};
        socklen_t size = sizeof(listens), address_size = sizeof(address);
        if (getsockopt(fd, SOL_SOCKET, SO_ACCEPTCONN, &listens, &size) == 0 && listens != 0 && getsockname(fd, (sockaddr*)&address, &address_size) == 0 && ntohs(address.sin_port) == g_Settings.Port)
            shutdown(fd, SHUT_RDWR);
    }
}

static void TestSleep()
{
    TestClient old;
    BreakListener();
    Check(WaitFor([] { const int fd = Connect(g_Settings.Port); close(fd); return fd >= 0; }) && TestClient().Gets("PWD", "257"), "after sleep, it listens again");
    Check(old.Gets("PWD", "257"), "and doesn't end connections that still work");
}

static void TestChanges()
{
    ServerSettings settings = g_Settings;
    TestClient old_login;
    settings.Password = "other";
    Set(settings);
    Check(old_login.Read().starts_with("421"), "a new password ends the old connections");
    Check(WaitFor(IsOn) && TestClient().Gets("PWD", "257"), "and works");

    TestClient old_port;
    const int port = settings.Port;
    settings.Port = FindFreePort();
    Set(settings);
    Check(old_port.Read().starts_with("421") && WaitFor(IsOn) && TestClient().Gets("PWD", "257") && Connect(port) < 0, "so does a new port");

    settings.Folder = "/shared/in";
    settings.NeedsLogin = false;
    Set(settings);
    WaitFor(IsOn);
    TestClient anyone(false);
    Check(anyone.Get("RETR file") == "0123456789" && anyone.Gets("USER x", "230") && anyone.Gets("PASS x", "230"), "without a login, everyone gets the folder");

    settings.Folder = "/gone";
    Set(settings);
    Check(WaitFor([] { return Server_GetStatus().Error == ServerError_NoFolder; }) && Server_GetStatus().State == ServerState_Starting, "it says if the folder is gone");
    usleep(2500000);
    Check(CountLogged("can't find the folder") == 1, "but logs it only once");
    mkdir((g_Console.SdCard + "/gone").c_str(), 0700);
    Check(WaitFor(IsOn) && Server_GetStatus().Error == ServerError_None, "and works once it's back");

    const int blocked = FindFreePort(), blocker = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(blocked);
    bind(blocker, (sockaddr*)&address, sizeof(address));
    listen(blocker, 1);
    settings.Port = blocked;
    Set(settings);
    Check(WaitFor([] { return Server_GetStatus().Error == ServerError_Port; }), "it says if something else uses the port");
    close(blocker);
    Check(WaitFor(IsOn), "and tries again");

    Check(Server_GetStatus().Address == "10.0.0.7", "the menu gets the address");
    g_Console.Address = htonl(INADDR_LOOPBACK);
    SkipMs(3000);
    Check(WaitFor([] { return Server_GetStatus().Address.empty(); }), "or none without a network");
    TestClient lost(false);
    g_Console.Address = inet_addr("10.0.0.7");
    SkipMs(3000);
    Check(WaitFor([] { return !Server_GetStatus().Address.empty(); }) && lost.Gets("PWD", "257"), "connections stay if it was only gone for a moment");
    g_Console.Address = inet_addr("10.0.0.8");
    SkipMs(3000);
    Check(WaitFor([] { return Server_GetStatus().Address == "10.0.0.8"; }) && lost.Read().starts_with("421"), "but not in another network, nobody could use them anymore");
    Check(WaitFor([] { return CountClients() == 0; }) && TestClient(false).Gets("PWD", "257"), "and that one works too");
}

static void TestStopping()
{
    TestClient idle, uploading;
    const int data = uploading.OpenData();
    uploading.Ask("STOR stopped");
    const std::string part(700000, 'p');
    (void)!send(data, part.data(), part.size(), 0);
    WaitFor([] { return Server_GetStatus().Clients[1].Moved == 700000; });
    const u64 start = armGetSystemTick();
    Server_Stop();
    Check(g_Console.OpenFiles == 0 && CountClients() == 0 && armGetSystemTick() - start < 3000000000, "before the plugin stops, it ends all connections and closes their files");
    Check(ReadFile("/shared/stopped") == part && uploading.Read().starts_with("426") && idle.Read().starts_with("421"), "what came is kept, and the clients know that it ended");
    close(data);
    Server_Stop();
    Check(Server_GetStatus().State == ServerState_Off, "it doesn't wait if it's off already");
}

int main()
{
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    char folder[] = "/tmp/ftp_test.XXXXXX";
    if (mkdtemp(folder) == nullptr)
        return 1;
    g_Console.SdCard = folder;
    g_Console.Address = inet_addr("10.0.0.7");
    mkdir((g_Console.SdCard + "/shared").c_str(), 0700);
    mkdir((g_Console.SdCard + "/shared/in").c_str(), 0700);

    Check(Server_Start() == 0 && Server_GetStatus().State == ServerState_Off && g_Console.OpenSockets == 0, "it's off at first");
    ServerSettings settings;
    settings.Port = FindFreePort();
    settings.User = "me";
    settings.Password = "secret 1";
    settings.Folder = "/shared";
    g_Console.SocketError = 0x123;
    Set(settings);
    Check(WaitFor([] { return Server_GetStatus().Error == ServerError_Network; }) && Server_GetStatus().Code == 0x123, "it says if there are no sockets");
    g_Console.SocketError = 0;
    Check(WaitFor(IsOn), "and tries again until it's on");
    TestLogin();
    TestFiles();
    TestFolder();
    TestReadOnly();
    TestLimits();
    TestTransfers();
    TestPieces();
    TestTurningOff();
    TestSleep();
    TestChanges();
    Set(settings);
    WaitFor(IsOn);
    TestStopping();
    Check(WaitFor([] { return g_Console.Threads == 1; }) && g_Console.OpenFiles == 0 && g_Console.OpenTimes == 0, "nothing stays open at the end");
    if (system((std::string("rm -r ") + folder).c_str()) != 0)
        return 1;
    return CheckResult();
}
