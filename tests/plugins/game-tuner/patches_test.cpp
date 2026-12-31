// changes the code of a fake game for its frame rate

#include "../../../plugins/game-tuner/patches.h"
#include "../../check.h"
#include "nx2-imgui/overlay.h"
#include <iterator>
#include <kaihen.h>
#include <map>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

static constexpr u64 Pid = 80, Main = 0x8000000, Small = 0x9000000, CodeSize = 0x200000;

struct FakeRegion
{
    u32             Type, Perm;
    std::vector<u8> Data;
};

static std::map<u64, FakeRegion> g_Memory;
static int g_Open, g_OpenGames;
static bool g_WasOpenTooLong;

u64 armGetSystemTickFreq() { return 1000000000; }
Result svcCloseHandle(Handle) { g_OpenGames--; return 0; }
Result svcGetInfo(u64* out, u32, Handle, u64) { *out = 0; return 0; }
void serviceClose(Service*) { g_Open--; }
Result kaihenOpenProcessMemoryService(Service*) { g_Open++; return 0; }
Result kaihenGetApplicationProcess(Service*, u64 pid, Handle*)
{
    g_OpenGames += pid == Pid;
    return pid == Pid ? 0 : 1;
}
Result kaihenQueryApplicationMemory(Service*, Handle, u64 address, MemoryInfo* out)
{
    const auto next = g_Memory.upper_bound(address);
    if (next != g_Memory.begin())
        if (const auto& [start, region] = *std::prev(next); address < start + region.Data.size())
        {
            *out = { start, region.Data.size(), region.Type, 0, region.Perm };
            return 0;
        }
    *out = { address, (next == g_Memory.end() ? 0 : next->first) - address, 0, 0, 0 };
    return 0;
}
Result kaihenReadApplicationMemory(Service*, Handle, u64 address, void* out, size_t size)
{
    const auto next = g_Memory.upper_bound(address);
    if (next == g_Memory.begin())
        return 1;
    const auto& [start, region] = *std::prev(next);
    if (size > 0x400000 || address + size > start + region.Data.size())
        return 1;
    memcpy(out, region.Data.data() + (address - start), size);
    return 0;
}
static bool             g_CanWrite = true;
static int              g_WritesLeft = -1; // until they fail
static std::vector<u64> g_Written;
Result kaihenWriteApplicationMemory(Service*, Handle, u64 address, const void* data, size_t size)
{
    if (!g_CanWrite || g_WritesLeft == 0)
        return 1;
    g_WritesLeft -= g_WritesLeft > 0;
    g_Written.push_back(address);
    auto& [start, region] = *std::prev(g_Memory.upper_bound(address));
    memcpy(region.Data.data() + (address - start), data, size);
    return 0;
}

static std::string g_Log;
void Overlay_Log(const char* format, ...)
{
    g_WasOpenTooLong |= g_OpenGames != 0;
    char line[256];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    g_Log = line;
}
bool Overlay_OpenSdCard() { g_WasOpenTooLong |= g_OpenGames != 0; return true; }

static void AddModule(u64 address, size_t size, u8 id, size_t note_at)
{
    g_Memory[address] = { MemType_CodeStatic, Perm_Rx, std::vector<u8>(size, 0x11) };
    FakeRegion data = { MemType_CodeStatic, Perm_R, std::vector<u8>(0x30000) };
    if (id != 0)
    {
        const u32 header[] = { 4, 20, 3, 0x554E47 };
        memcpy(&data.Data[note_at], header, sizeof(header));
        memset(&data.Data[note_at + sizeof(header)], id, 20);
    }
    g_Memory[address + size] = std::move(data);
}

// changed code can be a region of its own
static void SplitCode(u64 address, size_t at)
{
    FakeRegion& code = g_Memory[address];
    FakeRegion rest = { code.Type, code.Perm, std::vector<u8>(code.Data.begin() + at, code.Data.end()) };
    code.Data.resize(at);
    g_Memory[address + at] = std::move(rest);
}

static u32& Code(u32 offset) { return *(u32*)&g_Memory[Main].Data[offset]; }

static void SetFile(const char* text)
{
    FILE* f = fopen("sdmc:/config/nx2-imgui-game-tuner/patches/8B8B8B8B8B8B8B8B.txt", "wb");
    fputs(text, f);
    fclose(f);
}

// like the plugin does, a few times per second
static bool Update(FrameRate rate)
{
    Game game;
    if (R_FAILED(game.Open(Pid)))
        return false;
    Patches_FindGame(game);
    const bool ok = Patches_Apply(game, rate);
    game.Close();
    game.Disconnect();
    Patches_UseSdCard();
    return ok;
}

// the game goes on, but the plugin forgot it
static PatchState Start(const char* text, FrameRate rate = FrameRate_Own)
{
    if (text != nullptr)
        SetFile(text);
    g_Log.clear();
    Patches_Reset();
    Update(rate);
    Update(rate);
    g_Written.clear();
    return Patches_GetState();
}

static bool HasOwnCode() { return Code(0x1000) == 0x11111111 && Code(0x2000) == 0x11111111 && Code(0x3000) == 0x11111111; }
static bool Fails(const char* text) { return Start(text, FrameRate_120) == PatchState_Failed && !g_Log.empty() && HasOwnCode() && Update(FrameRate_120); }

int main()
{
    char folder[] = "/tmp/patches_test.XXXXXX";
    if (mkdtemp(folder) == nullptr || chdir(folder) != 0)
        return 1;
    AddModule(Main - 0x100000, 0x1000, 0x8A, 0); // the loader
    AddModule(Main, CodeSize, 0x8B, 0x2FFD0);
    Patches_Reset();
    Check(Patches_GetState() == PatchState_Unknown, "it doesn't say that there is none before it looked");
    Check(Start(nullptr, FrameRate_120) == PatchState_None && g_Log.empty() && HasOwnCode(), "most games have no patch");
    Check(Patches_GetFileName() == "8B8B8B8B8B8B8B8B.txt", "but it knows the name for one");
    for (const char* path : { "sdmc:", "sdmc:/config", "sdmc:/config/nx2-imgui-game-tuner", "sdmc:/config/nx2-imgui-game-tuner/patches" })
        mkdir(path, 0700);

    static constexpr char patch[] = "# a game\r\n\r\n[60]\r\n1000 = 11111111 60606060\r\n\r\n[120]\r\n1000 = 11111111 12012012\r\n2000 = 11111111 1F2003D5\r\n3000=11111111  abcdef01\r\n";
    Check(Start(patch) == PatchState_Ready && HasOwnCode() && Patches_HasRate(FrameRate_120) && !Patches_HasRate(FrameRate_30), "a patch does nothing until its frame rate is chosen");
    Check(Update(FrameRate_120) && Code(0x1000) == 0x12012012 && Code(0x2000) == 0x1F2003D5 && Code(0x3000) == 0xABCDEF01, "then the game gets all of it");
    Check(g_Written == std::vector<u64>{ Main + 0x1000, Main + 0x2000, Main + 0x3000 }, "from top to bottom");
    g_Written.clear();
    Update(FrameRate_120);
    Check(g_Written.empty(), "only once");
    Update(FrameRate_60);
    Check(Code(0x1000) == 0x60606060 && Code(0x2000) == 0x11111111 && Code(0x3000) == 0x11111111, "another frame rate has its own changes");
    Update(FrameRate_120);
    g_Written.clear();
    Update(FrameRate_30);
    Check(HasOwnCode() && g_Written == std::vector<u64>{ Main + 0x3000, Main + 0x2000, Main + 0x1000 }, "one without any gives the game its own code again, from bottom to top");

    Update(FrameRate_120);
    Check(Start(patch, FrameRate_120) == PatchState_Ready && Update(FrameRate_Own) && HasOwnCode(), "after a crash of the plugin, it can still take them back");
    g_CanWrite = false;
    Check(!Update(FrameRate_120) && !g_Log.empty() && Patches_GetState() == PatchState_Blocked, "it says if the code can't change");
    g_Log.clear();
    Check(!Update(FrameRate_120) && g_Log.empty(), "but only once");
    g_CanWrite = true;
    Check(Update(FrameRate_120) && Code(0x3000) == 0xABCDEF01 && Patches_GetState() == PatchState_Ready && Update(FrameRate_Own), "and tries again");
    g_CanWrite = false;
    Check(!Update(FrameRate_120) && !g_Log.empty(), "it says it again if that worked meanwhile");
    g_CanWrite = true;
    Update(FrameRate_Own);

    g_WritesLeft = 1;
    const bool is_cut_off = !Update(FrameRate_120) && Code(0x1000) == 0x12012012 && Code(0x2000) == 0x11111111;
    g_WritesLeft = -1;
    Check(is_cut_off && Update(FrameRate_Own) && HasOwnCode(), "if only a part of it worked, that is taken back too");

    Code(0x2000) = 0x22222222;
    const bool is_other = Start(patch, FrameRate_120) == PatchState_Failed && g_Log.find("2000 has 22222222") != std::string::npos;
    Code(0x2000) = 0x11111111;
    Check(is_other && HasOwnCode() && strcmp(Patches_GetFailure(), "the game's code is different") == 0, "if one place is different, nothing changes");
    Check(Fails("[120]\n1000 = 11111111\n") && strcmp(Patches_GetFailure(), "it has a mistake") == 0, "a line needs both values");
    Check(Fails("[120]\n1000 = 11111111 222222"), "with all their digits, so not if the file was cut off");
    Check(Fails("[120]\n1000 = 11111111 22222222 33333333\n"), "and not more");
    Check(Fails("1000 = 11111111 22222222\n"), "it has to be for a frame rate");
    Check(Fails("[90]\n1000 = 11111111 22222222\n"), "that the plugin has");
    Check(Fails("[120]\n1002 = 11111111 22222222\n"), "and start where an instruction does");
    Check(Fails("[120]\n1000 = 11111111 22222222\n1000 = 11111111 33333333\n"), "no place can change twice");
    Check(Fails("[60]\n1000 = 11111111 22222222\n[120]\n1000 = 33333333 22222222\n"), "or have two values of its own");
    Check(Fails("[120]\n7f000000 = 11111111 22222222\n"), "and inside of the game");
    Check(Fails("# nothing\n"), "an empty file is a mistake");
    Check(Fails(std::string(0x10001, '#').c_str()), "and so is a very large one");

    SplitCode(Main, 0x100000);
    Check(Start(patch, FrameRate_120) == PatchState_Ready && Code(0x3000) == 0xABCDEF01, "the game's code can have more than one region");
    g_Memory.erase(Main + 0x100000);

    AddModule(Main, CodeSize, 0, 0);
    Check(Start(patch, FrameRate_120) == PatchState_None && HasOwnCode() && Patches_GetFileName().empty(), "a game without a version has none");
    AddModule(Main, CodeSize, 0x8C, 0);
    Check(Start(patch, FrameRate_120) == PatchState_None && HasOwnCode(), "nor does another version");
    Check(g_Open == 0 && g_OpenGames == 0 && !g_WasOpenTooLong, "nothing stays open, and it doesn't use the sd card while the game is");
    if (chdir("/") != 0 || system((std::string("rm -r ") + folder).c_str()) != 0)
        return 1;
    return CheckResult();
}
