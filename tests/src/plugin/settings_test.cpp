// saves to a folder on the pc

#include "../../check.h"
#include "log.h"
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static bool g_HasSdCard = false;
static int  g_Commits;

u64 armGetSystemTick() { return 0; }
u64 armTicksToNs(u64 tick) { return tick; }
Result fsInitialize() { return 0; }
void fsExit() {}
Result fsdevMountSdmc() { return g_HasSdCard ? 0 : 1; }
Result fsdevGetLastResult() { return 0; }
Result fsdevCommitDevice(const char*) { g_Commits++; return 0; }
Result fsdevUnmountAll() { return 0; }

extern "C" [[noreturn]] void __assert_func(const char* file, int line, const char* function, const char* expression);

static bool Loads(const char* expected)
{
    char text[32];
    return Overlay_LoadSettings(text, sizeof(text)) && strcmp(text, expected) == 0;
}

int main()
{
    static constexpr const char* path = "sdmc:/config/test/config.ini";
    static constexpr const char* temporary = "sdmc:/config/test/config.ini.tmp";
    char folder[] = "/tmp/settings_test.XXXXXX", text[8];
    if (mkdtemp(folder) == nullptr || chdir(folder) != 0 || mkdir("sdmc:", 0700) != 0)
        return 1;
    Log_SetName("test");
    Check(!Overlay_LoadSettings(text, sizeof(text)) && !Overlay_SaveSettings("a"), "without the sd card it fails");

    g_HasSdCard = true;
    Check(Loads(""), "no settings yet is not an error");
    Check(Overlay_SaveSettings("first") && Loads("first") && g_Commits > 0, "it creates the folder, and loads what was saved");
    Check(Overlay_SaveSettings("second") && Loads("second") && access(temporary, F_OK) != 0, "saving again replaces it");
    Check(rename(path, temporary) == 0 && Loads("second"), "nothing is lost when saving is cut off");
    Check(remove(temporary) == 0 && mkdir(temporary, 0700) == 0 && !Overlay_SaveSettings("third") && rmdir(temporary) == 0, "a file that can't be written is an error");
    Check(Overlay_SaveSettings("too long") && !Overlay_LoadSettings(text, sizeof(text)) && text[0] == 0, "settings that don't fit are an error, not cut off");
    Check(remove(path) == 0 && mkdir(path, 0700) == 0 && !Overlay_LoadSettings(text, sizeof(text)), "a file that can't be read is an error");

    char line[128] = {};
    FILE* log = fopen("sdmc:/logs/test.log", "r");
    Check(log != nullptr && fgets(line, sizeof(line), log) != nullptr && strstr(line, "can't write sdmc:/config/test/config.ini") != nullptr, "the log says what went wrong, and has a folder of its own");
    if (log != nullptr)
        fclose(log);

    // it ends the program
    const pid_t child = fork();
    if (child == 0)
        __assert_func("/opt/imgui/imgui.cpp", 12, "NewFrame", "g.Initialized");
    int status = 0;
    waitpid(child, &status, 0);
    log = fopen("sdmc:/logs/test.log", "r");
    while (log != nullptr && fgets(line, sizeof(line), log) != nullptr) {}
    Check(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT && strstr(line, "imgui.cpp:12: g.Initialized") != nullptr, "a failed assert is the last thing in the log");
    if (log != nullptr)
        fclose(log);

    rmdir(path);
    remove("sdmc:/logs/test.log");
    rmdir("sdmc:/logs");
    rmdir("sdmc:/config/test");
    rmdir("sdmc:/config");
    rmdir("sdmc:");
    rmdir(folder);
    return CheckResult();
}
