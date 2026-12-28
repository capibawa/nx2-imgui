// writes to a folder on the pc

#include "install.h"
#include "../../check.h"
#include "log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#define FOLDER "sdmc:/kaihen/contents/0400f2c0115b6000"
#define MOD FOLDER "/mods/Cheat Helper"

static constexpr const char* Flag = MOD "/on.flag", *List = MOD "/moved.txt", *Ini = MOD "/mod.ini";

static int    g_Commits, g_FailAt; // the number of the one that fails, or 0
static Result g_CommitResult;

u64 armGetSystemTick() { return 0; }
u64 armTicksToNs(u64 tick) { return tick; }
Result fsInitialize() { return 0; }
void fsExit() {}
Result fsdevMountSdmc() { return 0; }
Result fsdevGetLastResult() { return 0; }
Result fsdevCommitDevice(const char*) { return ++g_Commits == g_FailAt ? 1 : g_CommitResult; }
Result fsdevUnmountAll() { return 0; }

static bool Exists(const char* path) { return access(path, F_OK) == 0; }

static bool WriteFile(const char* path, const char* text)
{
    FILE* f = fopen(path, "w");
    return f != nullptr && fputs(text, f) >= 0 && fclose(f) == 0;
}

static bool WriteHelper(const char* path, const HelperFile& helper)
{
    FILE* f = fopen(path, "wb");
    return f != nullptr && fwrite(helper.Data, 1, helper.Size, f) == helper.Size && fclose(f) == 0;
}

static std::string ReadFile(const char* path)
{
    char text[1024] = {};
    if (FILE* f = fopen(path, "r"))
    {
        text[fread(text, 1, sizeof(text) - 1, f)] = 0;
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
    const HelperFile helper = { data, sizeof(data), "1.2.3" };
    const auto add = [&] { return Install_Add(program_id, helper); };
    const auto get_state = [&] { return Install_GetState(program_id, helper); };

    Check(get_state() == Install_None, "it's not there at first");
    Check(Install_RemoveAll(helper) == 0, "there is nothing to remove without a contents folder");
    Check(add() && get_state() == Install_Added && Exists(FOLDER "/exefs/subsdk8") && !Exists(FOLDER "/helper.tmp"), "it goes where kaihen looks");
    Check(ReadFile(Ini).find("version=1.2.3\n") != std::string::npos && ReadFile(List) == "exefs/subsdk8\n" && Exists(Flag),
        "it's a mod that is on, with a version");
    Check(rename(FOLDER "/mods", FOLDER "/backup") == 0 && WriteFile(FOLDER "/mods", "file") && !add() &&
        Exists(FOLDER "/exefs/subsdk8") && ReadFile(FOLDER "/mods") == "file", "a failed scan leaves the installed file in place");
    if (remove(FOLDER "/mods") != 0 || rename(FOLDER "/backup", FOLDER "/mods") != 0)
        return 1;
    data[0xA0] = 1;
    Check(get_state() == Install_None && add() && get_state() == Install_Added && !Exists(FOLDER "/exefs/subsdk9"), "a new version replaces the old one");
    Check(Install_RemoveAll(helper) == 1 && Install_RemoveAll(helper) == 0 && get_state() == Install_None && !Exists(FOLDER "/exefs/subsdk8") && !Exists(MOD), "it can be removed");

    g_CommitResult = 0x1234;
    Check(!add() && !Exists(FOLDER "/exefs/subsdk8") && !Exists(FOLDER "/helper.tmp") && ReadFile("sdmc:/logs/test.log").find("0x1234") != std::string::npos,
        "when it can't be written, nothing is left and the log says why");
    Check(WriteFile(FOLDER "/helper.tmp", "half") && !add() && !Exists(FOLDER "/exefs/subsdk8") && !Exists(FOLDER "/helper.tmp"), "also not half a file from a time that was cut off");
    g_CommitResult = 0;
    g_Commits = 0;
    Check(add() && g_Commits > 0 && (g_Commits = 0, Install_RemoveAll(helper)) == 1 && g_Commits > 0, "both reach the sd card before a restart");

    // what the mod plugin does
    Check(add() && remove(Flag) == 0 && get_state() == Install_Off, "it can be turned off while the game runs");
    mkdir(MOD "/exefs", 0700);
    Check(rename(FOLDER "/exefs/subsdk8", MOD "/exefs/subsdk8") == 0 && get_state() == Install_Off, "and stays off");
    Check(add() && Exists(FOLDER "/exefs/subsdk8"), "it can reuse its own slot after a scan");
    if (remove(Flag) != 0 || mkdir(MOD "/exefs", 0700) != 0 || rename(FOLDER "/exefs/subsdk8", MOD "/exefs/subsdk8") != 0)
        return 1;
    Check(WriteFile(Flag, "") && get_state() == Install_Added, "if it's turned on there, it's ready for the next start");
    Check(WriteFile(FOLDER "/exefs/subsdk8", "another mod") && get_state() == Install_Blocked, "but not with another mod in its place");
    Check(add() && get_state() == Install_Added && Exists(FOLDER "/exefs/subsdk9") && !Exists(MOD "/exefs"), "turning it on here finds another place");
    remove(FOLDER "/exefs/subsdk8");
    data[0xA0] = 2;
    remove(Flag);
    mkdir(MOD "/exefs", 0700);
    Check(rename(FOLDER "/exefs/subsdk9", MOD "/exefs/subsdk9") == 0 && get_state() == Install_Off && WriteFile(Flag, "") && get_state() == Install_None && add() && get_state() == Install_Added && Exists(FOLDER "/exefs/subsdk8"),
        "one that was off during an update has to be replaced, even if it's turned on there");
    Install_RemoveAll(helper);

    Check(WriteFile(FOLDER "/exefs/subsdk7", "") && WriteFile(FOLDER "/exefs/subsdk9", "another mod") && add() && Exists(FOLDER "/exefs/subsdk8") && ReadFile(List) == "exefs/subsdk8\n",
        "it doesn't replace other mods");
    Check(Install_RemoveAll(helper) == 1 && Exists(FOLDER "/exefs/subsdk9") && Exists(FOLDER "/exefs/subsdk7") && !Exists(FOLDER "/exefs/subsdk8"), "or remove them");
    remove(FOLDER "/exefs/subsdk7");

    // as 0.4.0 did it
    Check(WriteFile(FOLDER "/exefs/subsdk9", "") && (Install_MakeMod(program_id, helper), !Exists(MOD)), "a game without the helper gets no folder");
    WriteHelper(FOLDER "/exefs/subsdk9", helper);
    Install_MakeMod(program_id, helper);
    Check(ReadFile(List) == "exefs/subsdk9\n" && Exists(Flag) && get_state() == Install_Added && Install_RemoveAll(helper) == 1 && !Exists(MOD), "one that was there before it was a mod becomes one");

    // 0.4.0 added it again while it was off
    mkdir(MOD, 0700);
    mkdir(MOD "/exefs", 0700);
    WriteHelper(FOLDER "/exefs/subsdk9", helper);
    WriteHelper(MOD "/exefs/subsdk8", helper);
    WriteFile(MOD "/exefs/subsdk7", "another mod");
    Install_MakeMod(program_id, helper);
    Check(ReadFile(List) == "exefs/subsdk9\n" && Exists(Flag) && !Exists(MOD "/exefs/subsdk8") && ReadFile(MOD "/exefs/subsdk7") == "another mod",
        "the folder of a mod is for the helper that is in place, not for one that was off");
    remove(MOD "/exefs/subsdk7");
    // the last file was never written, or it's about a helper that is gone
    remove(List);
    Install_MakeMod(program_id, helper);
    const bool is_finished = ReadFile(List) == "exefs/subsdk9\n";
    WriteFile(List, "exefs/subsdk8\n");
    Install_MakeMod(program_id, helper);
    Check(is_finished && ReadFile(List) == "exefs/subsdk9\n", "a folder that isn't finished or is about another place is put right");
    // the mod plugin adds lines
    WriteFile(List, "exefs/subsdk8\n\t\nexefs/subsdk9\n");
    remove(Flag);
    Install_MakeMod(program_id, helper);
    Check(!Exists(Flag) && get_state() == Install_Off, "one that was turned off while the game runs isn't turned on");
    Install_RemoveAll(helper);

    WriteHelper(FOLDER "/exefs/subsdk9", helper);
    data[0xA0] = 3;
    Install_MakeMod(program_id, helper);
    Check(ReadFile(List) == "exefs/subsdk9\n" && Exists(Flag) && ReadFile(Ini).starts_with("name=Cheat Helper\n") && ReadFile(Ini).find("version") == std::string::npos,
        "one of another build becomes a mod too, without a version");
    Install_RemoveAll(helper);

    // mods that are off, or wait until the game is closed
    for (const char* path : { FOLDER "/mods/A", FOLDER "/mods/A/exefs", MOD, MOD "/exefs" })
        mkdir(path, 0700);
    WriteFile(FOLDER "/mods/A/exefs/subsdk8", "another mod");
    WriteFile(MOD "/exefs/subsdk9", "another mod");
    Check(add() && ReadFile(List) == "exefs/subsdk7\n" && Exists(FOLDER "/exefs/subsdk7") && Exists(MOD "/exefs/subsdk9"), "it leaves room for mods that aren't in place yet");
    Install_RemoveAll(helper);
    for (int slot = 0; slot < 8; slot++)
        WriteFile((FOLDER "/mods/A/exefs/subsdk" + std::to_string(slot)).c_str(), "another mod");
    Check(add() && Exists(FOLDER "/exefs/subsdk8"), "but not if they need all of it");
    Install_RemoveAll(helper);
    if (system("rm -r " FOLDER "/mods") != 0)
        return 1;

    // the last write of all
    g_Commits = 0;
    add();
    g_FailAt = g_Commits;
    Install_RemoveAll(helper);
    g_Commits = 0;
    Check(add() && Exists(FOLDER "/exefs/subsdk8") && !Exists(MOD), "if its folder can't be written, it stays on without one");
    g_FailAt = 0;
    Install_RemoveAll(helper);

    // a folder can't be read as a file
    remove(FOLDER "/exefs/subsdk9");
    Check(mkdir(FOLDER "/exefs/subsdk9", 0700) == 0 && Install_RemoveAll(helper) == -1, "it says when it can't read a file");
    if (chdir("/") != 0 || system((std::string("rm -r ") + folder).c_str()) != 0)
        return 1;
    return CheckResult();
}
