// writes to a folder on the pc

#include "install.h"
#include "../check.h"
#include "log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#define FOLDER "sdmc:/kaihen/contents/0400f2c0115b6000"

static int    g_Commits;
static Result g_CommitResult;

u64 armGetSystemTick() { return 0; }
u64 armTicksToNs(u64 tick) { return tick; }
Result fsInitialize() { return 0; }
void fsExit() {}
Result fsdevMountSdmc() { return 0; }
Result fsdevGetLastResult() { return 0; }
Result fsdevCommitDevice(const char*) { g_Commits++; return g_CommitResult; }
Result fsdevUnmountAll() { return 0; }

static bool Exists(const char* path) { return access(path, F_OK) == 0; }

static bool WriteFile(const char* path, const char* text)
{
    FILE* f = fopen(path, "w");
    return f != nullptr && fputs(text, f) >= 0 && fclose(f) == 0;
}

static std::string ReadFile(const char* path)
{
    char text[1024] = {};
    if (FILE* f = fopen(path, "r"))
    {
        fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
    }
    return text;
}

int main()
{
    static constexpr u64 program_id = 0x0400f2c0115b6001;
    Log_SetName("test");
    char folder[] = "/tmp/install_test.XXXXXX";
    if (mkdtemp(folder) == nullptr || chdir(folder) != 0 || mkdir("sdmc:", 0700) != 0 || mkdir("sdmc:/kaihen", 0700) != 0)
        return 1;
    u8 data[0x200] = { 'N', 'S', 'O', '0' };
    memset(data + 0x40, 7, 16);
    const HelperFile helper = { data, sizeof(data) };

    Check(!Install_IsInstalled(program_id, helper), "it's not there at first");
    Check(Install_Add(program_id, helper) && Install_IsInstalled(program_id, helper) && Exists(FOLDER "/exefs/subsdk9") && !Exists(FOLDER "/helper.tmp"), "it goes where kaihen looks");
    data[0xA0] = 1;
    Check(!Install_IsInstalled(program_id, helper) && Install_Add(program_id, helper) && Install_IsInstalled(program_id, helper) && !Exists(FOLDER "/exefs/subsdk8"), "a new version replaces the old one");
    Check(Install_RemoveAll(helper) == 1 && Install_RemoveAll(helper) == 0 && !Install_IsInstalled(program_id, helper) && !Exists(FOLDER "/exefs/subsdk9"), "it can be removed");

    g_CommitResult = 0x1234;
    Check(!Install_Add(program_id, helper) && !Exists(FOLDER "/exefs/subsdk9") && !Exists(FOLDER "/helper.tmp") && ReadFile("sdmc:/logs/test.log").find("0x1234") != std::string::npos,
        "when it can't be written, nothing is left and the log says why");
    g_CommitResult = 0;
    g_Commits = 0;
    Check(Install_Add(program_id, helper) && g_Commits > 0 && (g_Commits = 0, Install_RemoveAll(helper)) == 1 && g_Commits > 0, "both reach the sd card before a restart");

    Check(WriteFile(FOLDER "/exefs/subsdk7", "") && WriteFile(FOLDER "/exefs/subsdk9", "another mod") && Install_Add(program_id, helper) && Exists(FOLDER "/exefs/subsdk8"), "it doesn't replace other mods");
    Check(Install_RemoveAll(helper) == 1 && Exists(FOLDER "/exefs/subsdk9") && Exists(FOLDER "/exefs/subsdk7") && !Exists(FOLDER "/exefs/subsdk8"), "or remove them");
    remove(FOLDER "/exefs/subsdk7");

    // a folder can't be read as a file
    remove(FOLDER "/exefs/subsdk9");
    Check(mkdir(FOLDER "/exefs/subsdk9", 0700) == 0 && Install_RemoveAll(helper) == -1, "it says when it can't read a file");
    rmdir(FOLDER "/exefs/subsdk9");
    static constexpr const char* folders[] = { FOLDER "/exefs", FOLDER, "sdmc:/kaihen/contents", "sdmc:/kaihen", "sdmc:/logs", "sdmc:" };
    remove("sdmc:/logs/test.log");
    for (const char* path : folders)
        rmdir(path);
    rmdir(folder);
    return CheckResult();
}
