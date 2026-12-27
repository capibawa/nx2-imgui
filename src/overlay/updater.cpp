#include "updater.h"
#include "../plugin/heap.h"
#include "../plugin/log.h"
#include "clock.h"
#include "hen.h"
#include "http.h"
#include "link.h"
#include "nx2-imgui/overlay.h"
#include "release.h"
#include <algorithm>
#include <atomic>
#include <errno.h>
#include <memory>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#define PLUGINS "sdmc:/kaihen/plugins/"

static constexpr char ReleaseUrl[] = "https://api.github.com/repos/capibawa/nx2-imgui/releases/latest";
static constexpr char DemoApp[] = "switch/nx2-imgui-demo.nro";
static constexpr u64  DayMs = 24 * 60 * 60 * 1000;
static constexpr u64  HenPollNs = 100000000, HenTimeoutMs = 30000;
static constexpr int  Priority = 0x2C; // the same as the menu
static constexpr size_t StackSize = 0x20000, MaxUnpacked = 0x400000, NetworkMemory = 0x200000;

static Updater g_Updater;
static u64     g_CheckedAt; // the last time that it worked, 0 for never
static bool    g_CanSave;

// only the thread uses this until it's done
static struct
{
    Thread                        Handle;
    bool                          IsStarted;
    std::atomic<bool>             IsDone, IsInstalling, ShouldStop;
    UpdateState                   Type; // what it does
    UpdateState                   Before; // it goes back to this if it fails
    bool                          WasCancelled;
    std::unique_ptr<HttpDownload> Download;
    Release                       Found;
    std::vector<std::string>      Plugins; // that were replaced and aren't restarted yet, without the overlay
    bool                          KnowsStopped; // those aren't in the list anymore
    std::string                   Error;
} g_Work;

// ---- in the thread

static bool Fail(const char* text)
{
    g_Work.Error = text;
    return false;
}

// size is 0 if it isn't known
static bool Download(size_t size, size_t needed_later)
{
    if (!Heap_HasRoom(size + needed_later + NetworkMemory))
        return Fail("There isn't enough memory. Stop a plugin first");
    // or it takes more than twice as much while it grows
    g_Work.Download->Body.reserve(size);
    SocketInitConfig config = {};
    config.tcp_tx_buf_size = config.tcp_tx_buf_max_size = 0x8000;
    config.tcp_rx_buf_size = 0x10000;
    config.tcp_rx_buf_max_size = 0x40000;
    config.sb_efficiency = 2;
    config.num_bsd_sessions = 2;
    config.bsd_service_type = BsdServiceType_Auto;
    Result rc = socketInitialize(&config);
    if (R_SUCCEEDED(rc))
    {
        rc = sslInitialize(1);
        if (R_SUCCEEDED(rc))
        {
            if (!Http_Get(g_Work.Download.get()))
                g_Work.Error = g_Work.Download->Error;
            sslExit();
        }
        socketExit();
    }
    if (R_FAILED(rc))
    {
        Overlay_Log("can't use the network: 0x%x", rc);
        return Fail("Can't use the network");
    }
    g_Work.WasCancelled = g_Work.Download->IsCancelled;
    return g_Work.Error.empty() && !g_Work.WasCancelled;
}

static void Check()
{
    if (!Download(0, 0))
        return;
    Release found;
    if (Release_Parse(g_Work.Download->Body, &found))
        g_Work.Found = found;
    else
        Fail("GitHub sent an answer that isn't valid");
}

static bool Exists(const std::string& path)
{
    struct stat info;
    return stat(path.c_str(), &info) == 0;
}

// if replacing it was cut off, there can be only the new one with the other name
static bool Exists(const std::string& path, const std::string& temporary) { return Exists(path) || Exists(temporary); }

static bool Replace(const ZipFile& file, const std::string& path, const std::string& temporary)
{
    std::string data;
    if (!Zip_Unpack(file, &data))
        return Fail("The download is broken");
    // half of one can be left from the last time
    if ((remove(temporary.c_str()) != 0 && errno != ENOENT) || !Overlay_ReplaceFile(path.c_str(), temporary.c_str(), data.data(), data.size()))
        return Fail("Can't write to the SD card. Is it full?");
    return true;
}

static std::string GetTemporary(const std::string& plugin) { return PLUGINS "." + plugin + ".tmp"; }

// the name if this is a plugin that is installed
static std::string GetPlugin(const std::string& file)
{
    static constexpr char folder[] = "kaihen/plugins/", type[] = ".nso";
    static constexpr size_t start = sizeof(folder) - 1, type_size = sizeof(type) - 1;
    if (file.size() <= start + type_size || file.compare(0, start, folder) != 0 || file.compare(file.size() - type_size, type_size, type) != 0)
        return {};
    const std::string name = file.substr(start, file.size() - start - type_size);
    if (name.find('/') != std::string::npos)
        return {};
    return Exists(PLUGINS + name + '/' + name + type) || Exists(PLUGINS + name + type, GetTemporary(name)) ? name : "";
}

static bool InstallFiles()
{
    if (!Overlay_OpenSdCard())
        return Fail("Can't open the SD card");
    std::vector<ZipFile> files;
    u8 hash[32];
    const std::string& zip = g_Work.Download->Body;
    sha256CalculateHash(hash, zip.data(), zip.size());
    if (zip.size() != g_Work.Found.Size || memcmp(hash, g_Work.Found.Hash, sizeof(hash)) != 0 || !Zip_Read(zip, &files))
        return Fail("The download is broken");
    // the overlay is the last one. if this is cut off, its version is still the old one, and the update is offered again
    const std::string own_file = "kaihen/plugins/" + std::string(LinkPluginName) + ".nso";
    std::stable_partition(files.begin(), files.end(), [&](const ZipFile& file) { return file.Name != own_file; });
    if (files.empty() || files.back().Name != own_file)
        return Fail("The download is broken");
    g_Work.Plugins.clear();
    g_Work.KnowsStopped = false;
    for (const ZipFile& file : files)
    {
        // hen only gives it 5 seconds
        if (g_Work.ShouldStop)
            return false;
        const std::string path = "sdmc:/" + file.Name;
        if (file.Name == DemoApp && Exists(path, path + ".tmp") && !Replace(file, path, path + ".tmp"))
            return false;
        // hen moves it into the plugin's folder when it starts it the next time
        const std::string name = GetPlugin(file.Name);
        if (name.empty())
            continue;
        if (!Replace(file, PLUGINS + name + ".nso", GetTemporary(name)))
            return false;
        if (name != LinkPluginName)
            g_Work.Plugins.push_back(name);
    }
    return true;
}

static void Install()
{
    if (!Download(g_Work.Found.Size, MaxUnpacked))
        return;
    g_Work.IsInstalling = true;
    InstallFiles();
    // the menu can be closed, then nothing else frees it for now
    std::string().swap(g_Work.Download->Body);
}

static Result RunAction(Service* hen, const std::string& name)
{
    HenAction action = { {}, HenActionType_Restart, 0 };
    strncpy(action.Name.name, name.c_str(), sizeof(action.Name.name) - 1);
    // it can still be busy with something else
    for (const u64 end = NowMs() + HenTimeoutMs;; svcSleepThread(HenPollNs))
    {
        const Result rc = serviceDispatchIn(hen, HenCommand_RunAction, action);
        if (rc != HenResult_Busy || NowMs() > end || g_Work.ShouldStop)
            return rc;
    }
}

static bool IsStopped(Service* hen, const std::string& name)
{
    HenPluginName plugin = {};
    strncpy(plugin.name, name.c_str(), sizeof(plugin.name) - 1);
    HenProcess process;
    return R_SUCCEEDED(serviceDispatchInOut(hen, HenCommand_GetProcess, plugin, process)) && process.State == HenState_Stopped;
}

static Result RestartPlugin(Service* hen, const std::string& name)
{
    for (const u64 end = NowMs() + HenTimeoutMs;;)
    {
        Result rc = RunAction(hen, name);
        HenActionStatus status = {};
        while (R_SUCCEEDED(rc) && status.Phase != HenActionPhase_Finished && !g_Work.ShouldStop && NowMs() < end)
        {
            svcSleepThread(HenPollNs);
            rc = serviceDispatchOut(hen, HenCommand_GetActionStatus, status);
        }
        if (R_SUCCEEDED(rc))
            rc = status.Phase == HenActionPhase_Finished ? status.Error : HenResult_StillRunning;
        // it's asked for 5 seconds each time
        if (rc != HenResult_StillRunning || NowMs() >= end || g_Work.ShouldStop)
            return rc;
    }
}

static void Restart()
{
    Service hen;
    Result rc = Link_OpenHen(&hen);
    if (R_SUCCEEDED(rc))
    {
        // they get the new version when someone starts them. but one that stops here and doesn't start is tried again
        if (!g_Work.KnowsStopped)
            std::erase_if(g_Work.Plugins, [&](const std::string& name) { return IsStopped(&hen, name); });
        g_Work.KnowsStopped = true;
        // after an error, the others can still be restarted
        std::erase_if(g_Work.Plugins, [&](const std::string& name)
        {
            const Result error = g_Work.ShouldStop ? 0 : RestartPlugin(&hen, name);
            if (R_FAILED(error))
                Overlay_Log("can't restart %s: 0x%x", name.c_str(), rc = error);
            return R_SUCCEEDED(error);
        });
        // without this one, there would be no menu that says what is wrong
        if (R_SUCCEEDED(rc) && !g_Work.ShouldStop)
            rc = RestartPlugin(&hen, LinkPluginName);
        serviceClose(&hen);
    }
    // this one can already be asked to stop, that's how it ends
    if (R_SUCCEEDED(rc) || g_Work.ShouldStop)
        return;
    Overlay_Log("can't restart the plugins: 0x%x", rc);
    Fail("Can't restart all plugins. Restart the console instead");
}

static void RunWork(void*)
{
    switch (g_Work.Type)
    {
    case UpdateState_Checking:    Check(); break;
    case UpdateState_Downloading: Install(); break;
    default:                      Restart(); break;
    }
    g_Work.IsDone = true;
}

// ---- in the menu

// nobody knows the names of its servers, and they are long
static std::string NameGitHub(std::string text, const std::string& url)
{
    const size_t start = strlen("https://");
    const std::string server = url.substr(start, url.find('/', start) - start);
    if (const size_t at = text.find(server); at != std::string::npos)
        text.replace(at, server.size(), "GitHub");
    return text;
}

static void Finish()
{
    Updater& u = g_Updater;
    auto& w = g_Work;
    threadWaitForExit(&w.Handle);
    threadClose(&w.Handle);
    w.IsStarted = false;
    u.Error = w.WasCancelled ? "" : w.Error;
    if (!u.Error.empty())
        Overlay_Log("update: %s", u.Error.c_str());
    if (w.Download != nullptr)
        u.Error = NameGitHub(u.Error, w.Download->Url);
    w.Download.reset();
    if (!u.Error.empty() || w.WasCancelled)
        u.State = w.Before;
    else if (w.Type == UpdateState_Downloading)
        u.State = UpdateState_Installed;
    else if (w.Type == UpdateState_Checking)
    {
        g_CheckedAt = NowMs();
        u.Version = w.Found.Version;
        u.Summary = w.Found.Summary;
        u.Size = w.Found.Size;
        u.State = Release_IsNewer(u.Version, APP_VERSION) ? UpdateState_Available : UpdateState_Newest;
    }
    // after a restart that worked, this one is about to stop
}

static void Start(UpdateState type, const char* url)
{
    auto& w = g_Work;
    if (w.IsStarted)
        return;
    // nobody knows if it's still the newest one
    w.Before = g_Updater.State == UpdateState_Newest ? UpdateState_Unknown : g_Updater.State;
    w.Type = g_Updater.State = type;
    w.Error.clear();
    g_Updater.Error.clear();
    g_Updater.Received = 0;
    w.IsDone = w.IsInstalling = w.WasCancelled = false;
    if (url != nullptr)
    {
        w.Download = std::make_unique<HttpDownload>();
        w.Download->Url = url;
    }
    Result rc = threadCreate(&w.Handle, RunWork, nullptr, nullptr, StackSize, Priority, -2);
    if (R_SUCCEEDED(rc))
    {
        rc = threadStart(&w.Handle);
        if (R_FAILED(rc))
            threadClose(&w.Handle);
    }
    w.IsStarted = R_SUCCEEDED(rc);
    if (w.IsStarted)
        return;
    Overlay_Log("can't start a thread: 0x%x", rc);
    w.Download.reset();
    g_Updater.State = w.Before;
    g_Updater.Error = "There isn't enough memory. Stop a plugin first";
}

static void LoadSettings()
{
    static bool was_loaded;
    if (was_loaded)
        return;
    was_loaded = true;
    char text[256];
    int checks = 0;
    g_CanSave = Overlay_LoadSettings(text, sizeof(text));
    g_Updater.ChecksDaily = sscanf(text, "check_for_updates = %d", &checks) == 1 && checks == 1;
}

void Updater_Open()
{
    LoadSettings();
    const bool can_check = g_Updater.State == UpdateState_Unknown || g_Updater.State == UpdateState_Newest || g_Updater.State == UpdateState_Available;
    const bool is_old = g_CheckedAt == 0 || NowMs() - g_CheckedAt >= DayMs;
    if (g_Updater.ChecksDaily && can_check && is_old)
        Updater_Check();
    else if (g_Updater.State == UpdateState_Newest && is_old)
        g_Updater.State = UpdateState_Unknown;
}

const Updater& Updater_Update()
{
    auto& w = g_Work;
    if (w.IsStarted && w.IsDone)
        Finish();
    if (w.IsStarted && w.Type == UpdateState_Downloading)
    {
        g_Updater.Received = w.Download->Received;
        if (w.IsInstalling)
            g_Updater.State = UpdateState_Installing;
    }
    return g_Updater;
}

void Updater_Check() { Start(UpdateState_Checking, ReleaseUrl); }
void Updater_Install() { Start(UpdateState_Downloading, g_Work.Found.Url.c_str()); }
void Updater_Restart() { Start(UpdateState_Restarting, nullptr); }

void Updater_Cancel()
{
    if (g_Work.IsStarted && g_Work.Download != nullptr)
        Http_Cancel(g_Work.Download.get());
}

void Updater_SetChecksDaily(bool checks)
{
    char text[64];
    snprintf(text, sizeof(text), "check_for_updates = %d\n", checks);
    g_Updater.CantSave = !g_CanSave || !Overlay_SaveSettings(text);
    if (!g_Updater.CantSave)
        g_Updater.ChecksDaily = checks;
}

void Updater_Exit()
{
    if (!g_Work.IsStarted)
        return;
    g_Work.ShouldStop = true;
    Updater_Cancel();
    threadWaitForExit(&g_Work.Handle);
    threadClose(&g_Work.Handle);
}
