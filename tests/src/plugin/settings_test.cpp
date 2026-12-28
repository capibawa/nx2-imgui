// saves to a folder on the pc

#include "../../check.h"
#include "log.h"
#include <errno.h>
#include <initializer_list>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static bool g_HasSdCard = false, g_IsFull;
static int  g_Commits;
static int  g_StepsLeft = -1; // until the power goes out, or -1

// each change of the sd card is a step. none works without power
static bool Step()
{
    if (g_StepsLeft == 0)
        errno = EIO;
    return g_StepsLeft != 0 && (g_StepsLeft < 0 || g_StepsLeft-- > 0);
}
static FILE* TestOpen(const char* path, const char* mode) { return mode[0] == 'r' || Step() ? fopen(path, mode) : nullptr; }
static size_t TestWrite(const void* data, size_t, size_t size, FILE* f) { return fwrite(data, 1, Step() && !g_IsFull ? size : size / 2, f); }
static int TestRename(const char* from, const char* to) { return Step() ? rename(from, to) : -1; }
static int TestRemove(const char* path) { return Step() ? remove(path) : -1; }

// the headers above have to come first, some of them undo these
#define fopen TestOpen
#define fwrite TestWrite
#define rename TestRename
#define remove TestRemove
#include "../../../src/plugin/log.cpp"
#include "../../../src/plugin/settings.cpp"
#undef fopen
#undef fwrite
#undef rename
#undef remove

u64 armGetSystemTick() { return 0; }
u64 armTicksToNs(u64 tick) { return tick; }
Result fsInitialize() { return 0; }
void fsExit() {}
Result fsdevMountSdmc() { return g_HasSdCard ? 0 : 1; }
Result fsdevGetLastResult() { return 0; }
Result fsdevCommitDevice(const char*) { g_Commits++; return Step() ? 0 : 1; }
Result fsdevUnmountAll() { return 0; }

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

    // the console can be turned off at any time, also twice in a row
    bool is_kept = true;
    for (const bool was_cut_off : { false, true })
    {
        int steps = 0;
        for (bool is_done = false; !is_done && steps < 100; steps++)
        {
            is_kept &= Overlay_SaveSettings("second") && (!was_cut_off || rename(path, temporary) == 0);
            g_StepsLeft = steps;
            is_done = Overlay_SaveSettings("third");
            g_StepsLeft = -1;
            is_kept &= Loads("third") || (!is_done && Loads("second"));
        }
        is_kept &= steps > 5 && steps < 100;
    }
    Check(is_kept, "nothing is lost when saving is cut off");
    g_IsFull = true;
    Check(!Overlay_SaveSettings("fourth") && Loads("third") && access(temporary, F_OK) != 0, "or when the sd card is full");
    Check(rename(path, temporary) == 0 && !Overlay_SaveSettings("fourth") && Loads("third"), "also after it was cut off");
    Check(remove(path) == 0 && !Overlay_SaveSettings("fourth") && Loads(""), "the first time too");
    g_IsFull = false;
    Check(Overlay_SaveSettings("fifth") && Loads("fifth"), "and it saves again later");

    Check(mkdir(temporary, 0700) == 0 && !Overlay_SaveSettings("third") && rmdir(temporary) == 0, "a file that can't be written is an error");
    Check(Overlay_SaveSettings("too long") && !Overlay_LoadSettings(text, sizeof(text)) && text[0] == 0, "settings that don't fit are an error, not cut off");
    char longer[16];
    Check(!Overlay_SaveSettings("new") && Overlay_LoadSettings(longer, sizeof(longer)) && strcmp(longer, "too long") == 0, "and saving doesn't replace them");
    Check(Overlay_SaveSettings("new") && Loads("new"), "until they were loaded");
    Check(!Overlay_LoadSettings(nullptr, 0) && !Overlay_SaveSettings("next") && Loads("new"), "an empty buffer blocks saving until a successful read");
    Check(Overlay_ReplaceFile(path, temporary, "a\0b", 3) && !Overlay_LoadSettings(text, sizeof(text)) && !text[0] && !Overlay_SaveSettings("next"), "a corrupt file isn't read as a shorter one or overwritten");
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
