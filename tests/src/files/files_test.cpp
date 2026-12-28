// saves to a fake sd card, which reads the messages as the console's fs does

#include "files.h"
#include "../../check.h"
#include "../../../src/common/draw.h"
#include "log.h"
#include "log_file.h"
#include "nx2-imgui/mod.h"
#include "nx2-imgui/overlay.h"
#include "service.h"
#include <kaihen.h>
#include <map>
#include <set>
#include <string.h>
#include <string>

enum : Handle { Handle_Ro = 1, Handle_Hen, Handle_Root, Handle_SdCard, Handle_File, Handle_Thread };
static constexpr Result NotFound = 0x202, Exists = 0x402, Locked = 0xE02, BadPath = 0x2EE602, Broken = 0x1234;

OverlayState g_Overlay;

static struct
{
    std::map<std::string, std::string> Files;
    std::set<std::string> Folders = { "" };
    std::set<Handle>      Open;
    std::string           OpenPath; // of the only open file
    u32                   OpenMode;
    int                   Commits, CallsLeft = -1; // until the console is turned off
    bool                  IsRefused, IsFull, IsLocked;
} g_Sd;

u64 armGetSystemTick() { return 12340000000; }
u64 armTicksToNs(u64 tick) { return tick; }

// the last line that is new
static std::string TakeLog()
{
    static u64 position;
    LogLine line = {};
    while (Log_Read(position, line)) {}
    return line.Text;
}

Result Service_OpenRo(Service* out) { g_Sd.Open.insert(Handle_Ro); serviceCreate(out, Handle_Ro); return 0; }
Result kaihenOpenHomebrewSession(Service* ro, Service* out)
{
    if (g_Sd.IsRefused || ro->session != Handle_Ro)
        return Broken;
    g_Sd.Open.insert(Handle_Hen);
    serviceCreate(out, Handle_Hen);
    return 0;
}
Result henGetFilesystemRoot(Service* hen, Handle* out)
{
    if (hen->session != Handle_Hen)
        return Broken;
    g_Sd.Open.insert(Handle_Root);
    *out = Handle_Root;
    return 0;
}

// ---- the console

// what the real one would refuse
static void Require(bool ok, const char* name)
{
    if (!ok)
        Check(false, name);
}

alignas(16) static u8 g_Tls[0x200];
void* armGetTls() { return g_Tls; }
Result svcCloseHandle(Handle handle)
{
    Require(g_Sd.Open.erase(handle) == 1, "closes each handle once");
    return 0;
}

static std::string GetFolder(const std::string& path) { return path.substr(0, path.rfind('/')); }

struct Call
{
    HipcParsedRequest Request;
    const CmifInHeader* Header;
    const u8* Data;
    char Reply[8] = {};
    size_t ReplySize = 0;
    Handle Object = INVALID_HANDLE;

    template <typename T> T Read(size_t offset) const { T value; memcpy(&value, Data + offset, sizeof(value)); return value; }
    // a message only has 42 bits of the address, the paths are all on the stack
    std::string GetPath(int index) const
    {
        const HipcStaticDescriptor& part = Request.data.send_statics[index];
        const u64 stack = (u64)__builtin_frame_address(0) >> 42 << 42;
        Require((int)Request.meta.num_send_statics > index && hipcGetStaticSize(&part) == FS_MAX_PATH, "sends whole paths");
        return (const char*)(stack | (u64)hipcGetStaticAddress(&part));
    }
};

static Result CallFolder(Call& call)
{
    auto& s = g_Sd;
    if (call.Header->command_id == 10)
    {
        s.Commits++;
        return 0;
    }
    const std::string path = call.GetPath(0);
    if (path[0] != '/')
        return BadPath;
    const bool has_folder = s.Folders.count(GetFolder(path)) != 0, is_file = s.Files.count(path) != 0, is_folder = s.Folders.count(path) != 0;
    switch (call.Header->command_id)
    {
        case 0:
            if (!has_folder || is_file || is_folder)
                return has_folder ? Exists : NotFound;
            s.Files[path] = std::string(call.Read<u64>(8), 0);
            return 0;
        case 1:
            if (is_file && s.IsLocked)
                return Locked;
            return is_folder ? NotFound : s.Files.erase(path) == 1 ? 0 : NotFound;
        case 2:
            if (!has_folder || is_folder)
                return has_folder ? Exists : NotFound;
            s.Folders.insert(path);
            return 0;
        case 5:
        {
            const std::string to = call.GetPath(1);
            if (s.Folders.count(GetFolder(to)) == 0)
                return NotFound;
            if (!is_file || s.Files.count(to) != 0 || s.Folders.count(to) != 0)
                return is_file ? Exists : NotFound;
            s.Files[to] = s.Files[path];
            s.Files.erase(path);
            return 0;
        }
        case 8:
            if (!is_file)
                return NotFound;
            if (s.Open.count(Handle_File) != 0 || s.IsLocked)
                return Locked;
            s.OpenPath = path;
            s.OpenMode = call.Read<u32>(0);
            s.Open.insert(call.Object = Handle_File);
            return 0;
    }
    return Broken;
}

static Result CallFile(Call& call)
{
    auto& s = g_Sd;
    std::string& file = s.Files.at(s.OpenPath);
    if (call.Header->command_id == 4)
    {
        const u64 size = file.size();
        memcpy(call.Reply, &size, call.ReplySize = sizeof(size));
        return 0;
    }
    const u64 offset = call.Read<u64>(8), size = call.Read<u64>(16);
    if (call.Header->command_id == 0 && s.OpenMode == 1)
    {
        const HipcBufferDescriptor& buffer = call.Request.data.recv_buffers[0];
        Require(call.Request.meta.num_recv_buffers == 1 && hipcGetBufferSize(&buffer) == size, "reads into a buffer of that size");
        const u64 count = file.copy((char*)hipcGetBufferAddress(&buffer), size, offset);
        memcpy(call.Reply, &count, call.ReplySize = sizeof(count));
        return 0;
    }
    if (call.Header->command_id != 1 || (s.OpenMode & 2) == 0 || s.IsFull)
        return Broken;
    const HipcBufferDescriptor& buffer = call.Request.data.send_buffers[0];
    Require(call.Request.meta.num_send_buffers == 1 && hipcGetBufferSize(&buffer) == size, "writes a buffer of that size");
    if (offset + size > file.size())
    {
        if ((s.OpenMode & 4) == 0)
            return Broken;
        file.resize(offset + size);
    }
    file.replace(offset, size, (const char*)hipcGetBufferAddress(&buffer), size);
    return 0;
}

Result svcSendSyncRequest(Handle session)
{
    Call call = { hipcParseRequest(g_Tls) };
    call.Header = (const CmifInHeader*)cmifGetAlignedDataStart(call.Request.data.data_words, g_Tls);
    call.Data = (const u8*)(call.Header + 1);
    if (call.Request.meta.type == CmifCommandType_Close)
        return 0;
    Result rc = 0;
    if (call.Request.meta.type == CmifCommandType_Control)
        call.ReplySize = sizeof(u16);
    else if (g_Sd.CallsLeft == 0)
        rc = Broken;
    else
    {
        g_Sd.CallsLeft -= g_Sd.CallsLeft > 0;
        if (session == Handle_Root && call.Header->command_id == 18)
            g_Sd.Open.insert(call.Object = Handle_SdCard);
        else
            rc = session == Handle_SdCard ? CallFolder(call) : session == Handle_File ? CallFile(call) : (Result)Broken;
    }
    memset(g_Tls, 0, sizeof(g_Tls));
    HipcRequest reply = hipcMakeRequestInline(g_Tls, .num_data_words = 16, .num_move_handles = call.Object != INVALID_HANDLE);
    if (call.Object != INVALID_HANDLE)
        reply.move_handles[0] = call.Object;
    CmifOutHeader* header = (CmifOutHeader*)cmifGetAlignedDataStart(reply.data_words, g_Tls);
    *header = { CMIF_OUT_HEADER_MAGIC, 0, rc, 0 };
    memcpy(header + 1, call.Reply, call.ReplySize);
    return 0;
}

// ---- the mod

static bool Loads(const char* expected)
{
    char text[32];
    return Overlay_LoadSettings(text, sizeof(text)) && strcmp(text, expected) == 0;
}

static bool HasOnlySdCard() { return g_Sd.Open == std::set<Handle>{ Handle_SdCard }; }

static void TestSettings()
{
    static constexpr const char* path = "/config/my-mod/config.ini";
    static constexpr const char* temporary = "/config/my-mod/config.ini.tmp";
    auto& files = g_Sd.Files;
    char text[8];
    Check(!Overlay_LoadSettings(text, sizeof(text)) && !Overlay_SaveSettings("a") && TakeLog().find("Name") != std::string::npos, "without a name there are no settings");
    g_Overlay.Info.Name = "my-mod";
    g_Sd.IsRefused = true;
    Check(!Overlay_LoadSettings(text, sizeof(text)) && !Overlay_SaveSettings("a") && TakeLog() == "can't open the sd card: 0x1234", "without kaihen's access it fails");
    Check(g_Sd.Open.empty(), "and leaves nothing open");
    g_Sd.IsRefused = false;
    Check(Loads("") && HasOnlySdCard(), "no settings yet is not an error");
    Check(Overlay_SaveSettings("first") && files[path] == "first" && Loads("first") && g_Sd.Commits > 0, "it creates the folder, and loads what was saved");
    Check(Overlay_SaveSettings("second") && Loads("second") && files.size() == 1, "saving again replaces it");
    Check(Overlay_SaveSettings("") && Loads("") && Overlay_SaveSettings("second") && TakeLog().empty(), "they can be empty");

    // the console can be turned off at any time, also twice in a row
    bool is_kept = true;
    for (const char* only : { path, temporary })
    {
        int calls = 0;
        for (bool is_done = false; !is_done && calls < 100; calls++)
        {
            files = { { only, "second" } };
            g_Sd.CallsLeft = calls;
            is_done = Overlay_SaveSettings("third");
            g_Sd.CallsLeft = -1;
            is_kept &= Loads("third") || (!is_done && Loads("second"));
        }
        is_kept &= calls > 5 && calls < 100;
    }
    Check(is_kept && HasOnlySdCard(), "nothing is lost when saving is cut off");
    g_Sd.IsFull = true;
    Check(!Overlay_SaveSettings("fourth") && Loads("third") && files.size() == 1 && TakeLog().find(path) != std::string::npos, "or when the sd card is full");
    files = { { temporary, "third" } };
    Check(!Overlay_SaveSettings("fourth") && Loads("third"), "also after it was cut off");
    files.clear();
    Check(!Overlay_SaveSettings("fourth") && Loads("") && files.empty(), "the first time too");
    g_Sd.IsFull = false;
    files[temporary] = "fifth";
    Check(Loads("fifth") && Overlay_SaveSettings("sixth") && Loads("sixth") && files.size() == 1, "saves again after it was cut off");

    Check(Overlay_SaveSettings("1234567") && Overlay_LoadSettings(text, sizeof(text)) && strcmp(text, "1234567") == 0, "settings can fill the text");
    Check(Overlay_SaveSettings("too long") && !Overlay_LoadSettings(text, sizeof(text)) && text[0] == 0, "those that don't fit are an error, not cut off");
    Check(!Overlay_SaveSettings("new") && files[path] == "too long", "and saving doesn't replace them");
    Check(Loads("too long") && Overlay_SaveSettings("new") && Loads("new"), "until they were loaded");
    Check(!Overlay_LoadSettings(nullptr, 0) && !Overlay_SaveSettings("next") && Loads("new"), "an empty buffer blocks saving until a successful read");
    files[path] = std::string("a\0b", 3);
    Check(!Overlay_LoadSettings(text, sizeof(text)) && !text[0] && !Overlay_SaveSettings("next") && files[path].size() == 3, "a corrupt file isn't read as a shorter one or overwritten");
}

static void TestFiles()
{
    auto& files = g_Sd.Files;
    char data[8] = "-------";
    u64 size = 0;
    Check(Mod_ReadFile("/a/b/c.bin", data, sizeof(data), &size) == Mod_FileNotFound, "a missing file has its own error");
    Check(Mod_AppendFile("/a/b/c.bin", "123", 3) == 0 && files["/a/b/c.bin"] == "123", "adding to a new file creates it, and its folders");
    Check(Mod_AppendFile("sdmc:/a/b/c.bin", "\0" "45", 3) == 0 && files["/a/b/c.bin"] == std::string("123\0" "45", 6), "and then goes on at its end");
    Check(Mod_ReadFile("sdmc:/a/b/c.bin", data, sizeof(data), &size) == 0 && size == 6 && memcmp(data, "123\0" "45-", 7) == 0, "reads all of it");
    Check(Mod_ReadFile("/a/b/c.bin", data, 2, &size) == 0 && size == 6, "or only the start");
    Check(Mod_ReadFile("/a/b/c.bin", nullptr, 0, &size) == 0 && size == 6, "or only its size");
    Check(Overlay_ReplaceFile("sdmc:/a/b/c.bin", "sdmc:/a/b/c.tmp", "new", 3) && files["/a/b/c.bin"] == "new" && files.count("/a/b/c.tmp") == 0, "replaces a whole file");
    Check(Overlay_ReplaceFile("/new/c.bin", "/c.tmp", "new", 3) && files["/new/c.bin"] == "new" && files.count("/c.tmp") == 0, "also with the temporary one in another folder");
    const std::string long_path(FS_MAX_PATH, 'a'), longest = "/" + std::string(FS_MAX_PATH - 2, 'a');
    Check(Mod_AppendFile(("/" + long_path).c_str(), "a", 1) == BadPath && Mod_AppendFile(longest.c_str(), "a", 1) == 0 && files.count(longest) == 1, "a path that is too long is an error");
    Check(HasOnlySdCard(), "closes the files");
}

// ---- the log

static void (*g_Run)(void*);
static Result g_ThreadError;
struct Slept { s64 Ns; };

Result svcGetInfo(u64* out, u32, Handle, u64) { *out = 0xFF; return 0; }
Result svcCreateThread(Handle* out, void* run, void*, void*, int, int)
{
    g_Run = (void (*)(void*))run;
    g_Sd.Open.insert(*out = Handle_Thread);
    return g_ThreadError;
}
Result svcSetThreadCoreMask(Handle, s32, u32) { return 0; }
Result svcStartThread(Handle) { return 0; }
void svcSleepThread(s64 ns) { throw Slept{ ns }; }

// until it sleeps. starting again is the same as going on after that. returns how long it wants to sleep
static s64 RunThread()
{
    try { g_Run(nullptr); } catch (const Slept& slept) { return slept.Ns; }
    return 0;
}

static void TestLog()
{
    static constexpr const char* path = "/logs/my-mod.log";
    std::string& file = g_Sd.Files[path];
    file = "of the last start";
    g_Sd.Folders.insert("/logs");
    TakeLog();
    g_ThreadError = Broken;
    LogFile_Start();
    Check(TakeLog().find("0x1234") != std::string::npos, "says why there's no file");
    g_ThreadError = 0;
    g_Sd.Open.erase(Handle_Thread);
    LogFile_Start();
    Check(HasOnlySdCard(), "the thread's handle isn't kept");

    // the ftp server sends the old one
    g_Sd.IsLocked = true;
    const s64 retry = RunThread();
    Check(file == "of the last start" && TakeLog() == "can't write /logs/my-mod.log: 0xe02", "says when it can't be written");
    RunThread();
    Check(TakeLog() == "", "but only once");
    g_Sd.IsLocked = false;
    const s64 interval = RunThread();
    Check(interval > 0 && interval < retry, "tries again, but not all the time");
    const std::string text = g_Sd.Files[path];
    Check(text.rfind("   12.34 settings need the Name in OverlayInfo\n", 0) == 0, "starts a new file, with what was logged before");
    Check(text.ends_with("   12.34 can't write /logs/my-mod.log: 0xe02\n"), "and the last line");

    std::string expected = text;
    const auto log = [&](const std::string& line) { Overlay_Log("%s", line.c_str()); expected += "   12.34 " + line + "\n"; };
    for (int i = 0; i < 500; i++)
        log(std::string(i % 240, 'a' + i % 26));
    RunThread();
    Check(g_Sd.Files[path] == expected, "writes many lines at once");
    g_Sd.IsFull = true;
    log("a");
    expected += "   12.34 can't write /logs/my-mod.log: 0x1234\n";
    RunThread();
    log("b");
    RunThread();
    g_Sd.IsFull = false;
    RunThread();
    Check(g_Sd.Files[path] == expected && HasOnlySdCard(), "loses nothing while it can't write");
    const int commits = g_Sd.Commits;
    RunThread();
    Check(g_Sd.Commits == commits, "and leaves the sd card alone if nothing is new");
}

int main()
{
    TestSettings();
    TestFiles();
    TestLog();
    return CheckResult();
}
