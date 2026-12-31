// updates the plugins in a folder on the pc, with a fake network and a fake hen

#include "../../check.h"
#include "hen.h"
#include "http.h"
#include "link.h"
#include "log.h"
#include "menu_settings.h"
#include "updater.h"
#include "zip.h"
#include <algorithm>
#include <functional>
#include <map>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>

#define PLUGINS "sdmc:/kaihen/plugins/"

static constexpr u64 Hour = 60 * 60 * 1000;

static struct
{
    u64         Ns = 1000000000;
    ThreadFunc  Thread;
    int         Services; // that are open
    bool        IsFull;   // the sd card
    bool        HasNoMemory;

    std::string           Answer, Zip, NetworkError;
    std::vector<std::string> Urls; // that were asked for
    std::function<void()> OnDownload; // halfway
    std::function<void()> OnHash;     // once all of it is there

    std::map<std::string, HenState>            States;
    std::map<std::string, std::vector<Result>> Results; // of a restart, one after another
    std::vector<std::string> Restarted;
    HenActionStatus          Status;
    bool                     StopsOverlay; // when it's restarted, like the real one
} g_Console;

u64 armGetSystemTick() { return g_Console.Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
void svcSleepThread(s64 ns) { g_Console.Ns += ns; }
Result fsInitialize() { return 0; }
void fsExit() {}
Result fsdevMountSdmc() { return 0; }
Result fsdevGetLastResult() { return 0; }
Result fsdevCommitDevice(const char*) { return g_Console.IsFull; }
Result fsdevUnmountAll() { return 0; }
bool Heap_HasRoom(size_t) { return !g_Console.HasNoMemory; }

// ---- threads. one only runs once Work() is called, or something waits for it

Result threadCreate(Thread*, ThreadFunc entry, void*, void*, size_t, int, int) { g_Console.Thread = entry; return 0; }
Result threadStart(Thread*) { return 0; }
Result threadClose(Thread*) { return 0; }
Result threadWaitForExit(Thread*)
{
    if (const ThreadFunc run = std::exchange(g_Console.Thread, nullptr))
        run(nullptr);
    return 0;
}

static const Updater& Work()
{
    threadWaitForExit(nullptr);
    return Updater_Update();
}

// ---- network

Result socketInitialize(const SocketInitConfig*) { g_Console.Services++; return 0; }
void socketExit() { g_Console.Services--; }
Result sslInitialize(u32) { g_Console.Services++; return 0; }
void sslExit() { g_Console.Services--; }
void Http_Cancel(HttpDownload* download) { download->IsCancelled = true; }

bool Http_Get(HttpDownload* download)
{
    auto& c = g_Console;
    c.Urls.push_back(download->Url);
    const std::string& body = download->Url.ends_with("/latest") ? c.Answer : c.Zip;
    download->Received = body.size() / 2;
    if (c.OnDownload)
        c.OnDownload();
    if (download->IsCancelled)
        return false;
    download->Error = c.NetworkError;
    if (!download->Error.empty())
        return false;
    download->Received = body.size();
    download->Body = body;
    return true;
}

// not the real one, but it changes with the data too
void sha256CalculateHash(void* out, const void* data, size_t size)
{
    if (g_Console.OnHash)
        g_Console.OnHash();
    const u64 hash = std::hash<std::string>()(std::string((const char*)data, size));
    memset(out, 0, 32);
    memcpy(out, &hash, sizeof(hash));
}

static void Release(const std::string& version, const std::string& zip)
{
    u8 hash[32];
    char digest[65];
    sha256CalculateHash(hash, zip.data(), zip.size());
    for (int i = 0; i < 32; i++)
        snprintf(digest + 2 * i, 3, "%02x", hash[i]);
    g_Console.Zip = zip;
    g_Console.Answer = R"({"tag_name":"v)" + version + R"(","assets":[{"name":"nx2-imgui-v)" + version + R"(.zip","size":)" + std::to_string(zip.size()) +
                       R"(,"digest":"sha256:)" + digest + R"(","browser_download_url":"https://host/zip"}],"body":"What's new."})";
}

// ---- hen

Result Link_OpenHen(Service*) { g_Console.Services++; return 0; }
void serviceClose(Service*) { g_Console.Services--; }

Result serviceDispatchImpl(Service*, u32 id, const void* in, size_t, void* out, size_t, ServiceDispatchParams)
{
    auto& c = g_Console;
    if (id == HenCommand_GetProcess)
    {
        const auto state = c.States.find((const char*)in);
        const HenProcess process = { 1, state != c.States.end() ? state->second : HenState_Stopped, 0 };
        memcpy(out, &process, sizeof(process));
        return 0;
    }
    HenAction action;
    memcpy(&action, in, sizeof(action));
    if (id != HenCommand_RunAction || action.Type != HenActionType_Restart)
        return HenResult_UnknownCommand;
    c.Restarted.push_back(action.Name.name);
    std::vector<Result>& results = c.Results[action.Name.name];
    const Result rc = results.empty() ? 0 : results.front();
    if (!results.empty())
        results.erase(results.begin());
    if (rc == HenResult_Busy)
        return rc;
    if (c.StopsOverlay && c.Restarted.back() == "nx2-imgui")
        Updater_Exit();
    c.Status = { .Error = rc };
    return 0;
}

Result fakeServiceDispatchOut(Service*, u32 id, void* out)
{
    if (id != HenCommand_GetActionStatus)
        return HenResult_UnknownCommand;
    memcpy(out, &g_Console.Status, sizeof(g_Console.Status));
    g_Console.Status.Phase = HenActionPhase_Finished; // the next time
    return 0;
}

// ---- files

static bool Exists(const std::string& path) { return access(path.c_str(), F_OK) == 0; }

static void Write(const std::string& path, const std::string& text)
{
    FILE* f = fopen(path.c_str(), "w");
    fputs(text.c_str(), f);
    fclose(f);
}

static std::string Read(const std::string& path)
{
    char text[64] = {};
    FILE* f = fopen(path.c_str(), "r");
    if (f == nullptr)
        return "";
    const size_t size = fread(text, 1, sizeof(text), f);
    fclose(f);
    return std::string(text, size);
}

static const std::string Zip = MakeZip({ Store("kaihen/plugins/", ""), Store("kaihen/plugins/nx2-imgui.nso", "new overlay"), Store("kaihen/plugins/nx2-imgui-fps.nso", "new fps"),
    Store("kaihen/plugins/nx2-imgui-ftp.nso", "new ftp"), Store("kaihen/plugins/nx2-imgui-mods.nso", "new mods"), Store("switch/nx2-imgui-demo.nro", "new demo"), Store("licenses.txt", "text") });

static const Updater& CheckNow()
{
    Updater_Check();
    return Work();
}

static const Updater& InstallNow()
{
    CheckNow();
    Updater_Install();
    return Work();
}

static bool IsNothingReplaced()
{
    return !Exists(PLUGINS "nx2-imgui.nso") && Read(PLUGINS "nx2-imgui-fps.nso") == "old fps" && !Exists(PLUGINS "nx2-imgui-ftp.nso") && Read("sdmc:/switch/nx2-imgui-demo.nro") == "old demo";
}

// ----

static void TestCheck()
{
    auto& c = g_Console;
    const Updater& u = Updater_Update();
    MenuSettings settings;
    settings.Load();
    Updater_Open(settings.ChecksDaily);
    Check(u.State == UpdateState_Unknown && !settings.ChecksDaily && c.Thread == nullptr, "opening the menu doesn't go online");

    Updater_Check();
    Check(Updater_Update().State == UpdateState_Checking && c.Urls.empty(), "it looks in a thread, so the menu doesn't wait");
    Updater_Check();
    Check(Work().State == UpdateState_Available && c.Urls.size() == 1 && c.Services == 0, "once, and closes the network after that");
    Check(u.Version == "0.11.0" && u.Summary == "What's new." && u.Size == Zip.size(), "it finds a newer version");
    Release("0.10.0", Zip);
    Check(CheckNow().State == UpdateState_Newest, "the same one is the newest");
    Release("0.9.9", Zip);
    Check(CheckNow().State == UpdateState_Newest, "also if an older one is out");
    Updater_Open(settings.ChecksDaily);
    const bool is_kept = u.State == UpdateState_Newest;
    c.Ns += 25 * Hour * 1000000;
    Updater_Open(settings.ChecksDaily);
    Check(is_kept && u.State == UpdateState_Unknown && c.Thread == nullptr, "a day later it doesn't say that anymore, without looking");

    c.NetworkError = "Can't find api.github.com. Is the console online?";
    Check(CheckNow().State == UpdateState_Unknown && u.Error == "Can't find GitHub. Is the console online?", "it says what is wrong with the network");
    Check(Read("sdmc:/logs/nx2-imgui.log").find("Can't find api.github.com") != std::string::npos, "and the log has the name of the server");
    c.NetworkError.clear();
    c.Answer = "<html>";
    Check(CheckNow().State == UpdateState_Unknown && !u.Error.empty(), "or with the answer");
    Release("0.11.0", Zip);
    Check(CheckNow().State == UpdateState_Available && u.Error.empty(), "and it can be tried again");
}

static void TestDaily()
{
    auto& c = g_Console;
    mkdir("sdmc:/config", 0700);
    mkdir("sdmc:/config/nx2-imgui", 0700);
    Write("sdmc:/config/nx2-imgui/config.ini", "check_for_updates = 1\n");
    const Updater& u = Updater_Update();
    MenuSettings settings;
    settings.Load();
    Updater_Open(settings.ChecksDaily);
    Check(settings.ChecksDaily && u.State == UpdateState_Checking && Work().State == UpdateState_Available, "with the setting it looks when the menu opens");
    c.Ns += 23 * Hour * 1000000;
    Updater_Open(settings.ChecksDaily);
    const bool is_quiet = c.Thread == nullptr;
    c.Ns += 2 * Hour * 1000000;
    Updater_Open(settings.ChecksDaily);
    Check(is_quiet && c.Thread != nullptr && Work().State == UpdateState_Available && c.Urls.size() == 2, "and again after a day, not before");

    c.NetworkError = "Can't find the server";
    c.Ns += 25 * Hour * 1000000;
    Updater_Open(settings.ChecksDaily);
    Check(Work().State == UpdateState_Available && u.LastStep == UpdateState_Checking, "without a network, it still knows what it found the last time, and that only the check failed");
    c.NetworkError.clear();
    Updater_Open(settings.ChecksDaily);
    Check(Work().State == UpdateState_Available && c.Urls.size() == 4, "and looks again the next time");

    Check(settings.Theme == MenuTheme_System, "an old settings file follows the console theme");
    settings.SetTheme(MenuTheme_Light);
    MenuSettings loaded;
    loaded.Load();
    Check(loaded.IsLight(false) && loaded.ChecksDaily, "a light theme survives a restart without disabling update checks");
    settings.SetChecksDaily(false);
    Check(!settings.ChecksDaily && Read("sdmc:/config/nx2-imgui/config.ini") == "check_for_updates = 0\ntheme = light\n", "it can be turned off");
    c.IsFull = true;
    settings.SetTheme(MenuTheme_Dark);
    Check(settings.Theme == MenuTheme_Light && settings.Error, "a failed save leaves the previous theme selected");
    settings.SetChecksDaily(true);
    Check(!settings.ChecksDaily && settings.Error, "a setting that can't be saved doesn't change");
    c.IsFull = false;
    settings.SetChecksDaily(true);
    Check(settings.ChecksDaily && !settings.Error && Read("sdmc:/config/nx2-imgui/config.ini") == "check_for_updates = 1\ntheme = light\n", "until it can");
    settings.SetHoldPlugin("my plugin");
    settings.SetTheme(MenuTheme_Dark);
    MenuSettings with_plugin;
    with_plugin.Load();
    Check(strcmp(with_plugin.HoldPlugin, "my plugin") == 0 && with_plugin.Theme == MenuTheme_Dark && with_plugin.ChecksDaily, "the plugin for holding c is kept, also with a space in its name");
    settings.SetHoldPlugin("");
    Check(Read("sdmc:/config/nx2-imgui/config.ini") == "check_for_updates = 1\ntheme = dark\n", "without one, older versions can still read the file");
    InstallNow();
    c.Ns += 25 * Hour * 1000000;
    Updater_Open(settings.ChecksDaily);
    Check(u.State == UpdateState_Installed && c.Thread == nullptr, "after an update it doesn't look anymore");
}

static void TestBrokenSettings()
{
    mkdir("sdmc:/config", 0700);
    mkdir("sdmc:/config/nx2-imgui", 0700);
    const std::string text(1000, 'x');
    Write("sdmc:/config/nx2-imgui/config.ini", text);
    MenuSettings settings;
    settings.Load();
    settings.SetChecksDaily(true);
    struct stat info;
    Check(settings.Error && stat("sdmc:/config/nx2-imgui/config.ini", &info) == 0 && info.st_size == 1000, "settings that can't be read aren't overwritten");

    const char* invalid = "check_for_updates = 0\ntheme = blue\n";
    Write("sdmc:/config/nx2-imgui/config.ini", invalid);
    MenuSettings broken;
    broken.Load();
    broken.SetTheme(MenuTheme_Dark);
    Check(broken.Error && Read("sdmc:/config/nx2-imgui/config.ini") == invalid, "an unknown theme is reported and left alone");

    const char* nameless = "theme = dark\n= light\n";
    Write("sdmc:/config/nx2-imgui/config.ini", nameless);
    MenuSettings without_name;
    without_name.Load();
    without_name.SetTheme(MenuTheme_Light);
    Check(without_name.Error && Read("sdmc:/config/nx2-imgui/config.ini") == nameless, "so is a line without a name");
}

static void TestInstall()
{
    auto& c = g_Console;
    CheckNow();
    float progress = 0;
    c.OnDownload = [&]
    {
        const Updater& u = Updater_Update();
        progress = u.State == UpdateState_Downloading ? (float)u.Received / u.Size : 0;
    };
    // left from an update that was cut off
    Write(PLUGINS ".nx2-imgui-ftp.tmp", "half");
    Updater_Install();
    const Updater& u = Work();
    Check(c.Urls.back() == "https://host/zip" && progress > 0.4f && progress < 0.6f, "it downloads the zip, and shows how far it is");
    Check(u.State == UpdateState_Installed && u.Version == "0.11.0" && c.Services == 0, "then it's installed");
    Check(Read(PLUGINS "nx2-imgui.nso") == "new overlay" && Read(PLUGINS "nx2-imgui-ftp.nso") == "new ftp" && Read(PLUGINS "nx2-imgui-ftp/nx2-imgui-ftp.nso") == "old ftp", "hen gets the new ones next to the folders of the old ones");
    Check(Read(PLUGINS "nx2-imgui-fps.nso") == "new fps" && Read("sdmc:/switch/nx2-imgui-demo.nro") == "new demo", "one without a folder is replaced, and the demo app");
    Check(!Exists(PLUGINS "nx2-imgui-mods.nso") && !Exists("sdmc:/licenses.txt"), "what isn't installed isn't added");
    Check(!Exists(PLUGINS ".nx2-imgui.tmp") && !Exists(PLUGINS ".nx2-imgui-ftp.tmp") && !Exists("sdmc:/switch/nx2-imgui-demo.nro.tmp"), "nothing else is left");
}

static void TestInstallWithout()
{
    remove("sdmc:/switch/nx2-imgui-demo.nro");
    Check(InstallNow().State == UpdateState_Installed && !Exists("sdmc:/switch/nx2-imgui-demo.nro"), "the demo app isn't added if it was removed");
}

static void TestInstallAfterCutOff()
{
    rename("sdmc:/switch/nx2-imgui-demo.nro", "sdmc:/switch/nx2-imgui-demo.nro.tmp");
    Check(InstallNow().State == UpdateState_Installed && Read("sdmc:/switch/nx2-imgui-demo.nro") == "new demo", "but it is if replacing it was cut off the last time");
}

static void TestInstallProblems()
{
    auto& c = g_Console;
    const Updater& u = CheckNow();
    const auto fails = [&] { Updater_Install(); Work(); return u.State == UpdateState_Available && !u.Error.empty() && IsNothingReplaced(); };
    c.Zip.back() ^= 1;
    Check(fails(), "a zip with another hash isn't installed");
    c.Zip.pop_back();
    Check(fails(), "one that is cut off neither");
    Release("0.11.0", "not a zip, but the hash is right");
    CheckNow();
    Check(fails(), "nor something else");
    Release("0.11.0", MakeZip({ Store("kaihen/plugins/nx2-imgui-fps.nso", "new fps") }));
    CheckNow();
    Check(fails(), "nor one without the overlay");
    Release("0.11.0", Zip);
    c.Answer.replace(c.Answer.find("\"size\":") + 7, std::to_string(Zip.size()).size(), std::to_string(HttpDownload::MaxSize + 1));
    CheckNow();
    const size_t requests = c.Urls.size();
    Check(fails() && c.Urls.size() == requests && u.Error.find("too large") != std::string::npos, "an oversized update is refused before starting the download");
    Release("0.11.0", Zip);
    CheckNow();
    c.NetworkError = "The connection was lost";
    Check(fails() && u.Error == "The connection was lost", "it says so if the network stops");
    c.NetworkError.clear();
    c.HasNoMemory = true;
    const size_t asked = c.Urls.size();
    Check(fails() && c.Urls.size() == asked, "without enough memory it doesn't start");
    c.HasNoMemory = false;
    c.IsFull = true;
    Check(fails(), "nothing is lost if the sd card is full");
    c.IsFull = false;

    c.OnDownload = Updater_Cancel;
    Updater_Install();
    Check(Work().State == UpdateState_Available && u.Error.empty() && IsNothingReplaced(), "it can be cancelled");
    c.OnDownload = nullptr;
    c.OnHash = Updater_Cancel;
    Updater_Install();
    Check(Work().State == UpdateState_Installed && u.Error.empty(), "and tried again. once it's downloaded, it's too late to cancel");
}

// the overlay is the last one, so its old version offers the update again
static void TestCutOff()
{
    Release("0.11.0", MakeZip({ Store("kaihen/plugins/nx2-imgui.nso", "new overlay"), Store("kaihen/plugins/nx2-imgui-fps.nso", "new fps"), { "kaihen/plugins/nx2-imgui-ftp.nso", "x", 9, true } }));
    Check(InstallNow().State == UpdateState_Available && Read(PLUGINS "nx2-imgui-fps.nso") == "new fps" && !Exists(PLUGINS "nx2-imgui.nso"), "if it stops halfway, the overlay is still the old one");
}

static void TestRestart()
{
    auto& c = g_Console;
    const Updater& u = InstallNow();
    c.Results["nx2-imgui-ftp"] = { HenResult_Busy, HenResult_StillRunning, 0 };
    Updater_Restart();
    const bool is_restarting = Updater_Update().State == UpdateState_Restarting && c.Restarted.empty();
    Work();
    Check(is_restarting && c.Restarted == std::vector<std::string>{ "nx2-imgui-ftp", "nx2-imgui-ftp", "nx2-imgui-ftp", "nx2-imgui" }, "it restarts what runs, asks again if that takes longer, and is the last one itself");
    Check(u.State == UpdateState_Restarting && u.Error.empty() && c.Services == 0, "it says so until it stops");
}

static void TestRestartProblems()
{
    auto& c = g_Console;
    c.States["nx2-imgui-fps"] = HenState_Running;
    const Updater& u = InstallNow();
    c.Results["nx2-imgui-fps"] = { HenResult_BadFile };
    Updater_Restart();
    Work();
    Check(c.Restarted == std::vector<std::string>{ "nx2-imgui-fps", "nx2-imgui-ftp" } && u.State == UpdateState_Installed && !u.Error.empty(), "if one doesn't start, the menu stays and says so");
    c.Results["nx2-imgui-fps"].assign(1000, HenResult_StillRunning);
    const u64 start = c.Ns;
    Updater_Restart();
    Work();
    Check(!u.Error.empty() && c.Ns - start < 60000000000, "it doesn't wait forever");
    c.Results.clear();
    c.States["nx2-imgui-fps"] = HenState_Stopped; // it was stopped, but the new one didn't start
    c.Restarted.clear();
    Updater_Restart();
    Work();
    Check(c.Restarted == std::vector<std::string>{ "nx2-imgui-fps", "nx2-imgui" } && u.Error.empty(), "what is left can be tried again, also if it doesn't run anymore");
}

static void TestRestartEnds()
{
    g_Console.StopsOverlay = true;
    InstallNow();
    Updater_Restart();
    Work();
    Check(g_Console.Restarted.back() == "nx2-imgui" && !Exists("sdmc:/logs/nx2-imgui.log"), "being stopped by its own restart isn't an error");
}

static void TestExit()
{
    auto& c = g_Console;
    Updater_Exit();
    CheckNow();
    Updater_Install();
    Updater_Exit();
    Check(c.Thread == nullptr && c.Services == 0 && IsNothingReplaced(), "stopping the plugin ends the download");
}

// each one starts with an update for an old version, in a process of its own like after a restart
static void Run(void (*test)())
{
    fflush(stdout);
    const pid_t child = fork();
    if (child == 0)
    {
        g_Failures = 0;
        char folder[] = "/tmp/updater_test.XXXXXX";
        if (mkdtemp(folder) == nullptr || chdir(folder) != 0)
            _exit(1);
        for (const char* path : { "sdmc:", "sdmc:/switch", "sdmc:/kaihen", "sdmc:/kaihen/plugins", PLUGINS "nx2-imgui", PLUGINS "nx2-imgui-ftp" })
            mkdir(path, 0700);
        Write(PLUGINS "nx2-imgui/nx2-imgui.nso", "old overlay");
        Write(PLUGINS "nx2-imgui-ftp/nx2-imgui-ftp.nso", "old ftp");
        Write(PLUGINS "nx2-imgui-fps.nso", "old fps");
        Write("sdmc:/switch/nx2-imgui-demo.nro", "old demo");
        g_Console.States = { { "nx2-imgui", HenState_Running }, { "nx2-imgui-ftp", HenState_Running } };
        Release("0.11.0", Zip);
        Log_SetName("nx2-imgui");
        test();
        if (system((std::string("rm -r ") + folder).c_str()) != 0)
            _exit(1);
        exit(g_Failures);
    }
    int status = 0;
    waitpid(child, &status, 0);
    g_Failures += WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

int main()
{
    for (const auto test : { TestCheck, TestDaily, TestBrokenSettings, TestInstall, TestInstallWithout, TestInstallAfterCutOff, TestInstallProblems, TestCutOff, TestRestart, TestRestartProblems, TestRestartEnds, TestExit })
        Run(test);
    return CheckResult();
}
