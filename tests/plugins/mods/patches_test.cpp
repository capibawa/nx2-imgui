// looks for code patches in a fake game

#include "../../../plugins/mods/patches.h"
#include "../../check.h"
#include <iterator>
#include <kaihen.h>
#include <map>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
Result kaihenWriteApplicationMemory(Service*, Handle, u64, const void*, size_t) { return 1; }
void Overlay_Log(const char*, ...) { g_WasOpenTooLong |= g_OpenGames != 0; }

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

static std::string GetPath(const char* id, const char* ending = ".ips")
{
    std::string name;
    for (int i = 0; i < 20; i++)
        name += id;
    return name + ending;
}

static std::string Write(const char* id, const std::string& patch, const char* ending = ".ips")
{
    const std::string path = GetPath(id, ending);
    FILE* f = fopen(path.c_str(), "wb");
    fwrite(patch.data(), 1, patch.size(), f);
    fclose(f);
    return path;
}

static PatchUse Get(const std::vector<std::string>& paths, u64 pid = Pid) { return Patches_Check(pid, { {}, paths })[1]; }

int main()
{
    char folder[] = "/tmp/patches_test.XXXXXX";
    if (mkdtemp(folder) == nullptr || chdir(folder) != 0)
        return 1;
    using namespace std::string_literals;
    AddModule(Main, CodeSize, 0x8B, 0x2FFD0);
    AddModule(Small, 0x1000, 0, 0);
    // 2 bytes at 0x1000 of the code, and 3 times the same at 0x2000
    const std::string ips = Write("8B", "PATCH\x00\x11\x00\x00\x02\xAA\xBB\x00\x21\x00\x00\x00\x00\x03\xCC""EOF"s);
    const std::string other = Write("8C", "PATCH\x00\x11\x00\x00\x02\xAA\xBB""EOF"s);
    Check(Get({ ips }) == PatchUse_NotUsed, "it sees that a patch isn't in the game");
    memcpy(&g_Memory[Main].Data[0x1000], "\xAA\xBB", 2);
    Check(Get({ ips }) == PatchUse_Used, "and that it is");
    memset(&g_Memory[Main].Data[0x1000], 0x22, 2);
    memset(&g_Memory[Main].Data[0x2000], 0xCC, 3);
    Check(Get({ ips }) == PatchUse_Used, "even if another mod changed a part of it");
    const std::string later = Write("8B", "PATCH\x00\x11\x01\x00\x02\x22\x22\x00\x31\x00\x00\x01\x33""EOF"s, ".later.ips");
    const std::string first = Write("8B", "PATCH\x00\x11\x00\x00\x02\xAA\xBB""EOF"s, ".first.ips");
    memset(&g_Memory[Main].Data[0x1001], 0x22, 2);
    Check(Patches_Check(Pid, { { first }, { later } }) == std::vector{ PatchUse_Replaced, PatchUse_Used }, "two mods can patch the same code, then only the last one is there");
    const std::string both = Write("8B", "PATCH\x00\x11\x00\x00\x02\xAA\xBB\x00\x41\x00\x00\x01\x44""EOF"s, ".both.ips");
    Check(Patches_Check(Pid, { { both }, { later } }) == std::vector{ PatchUse_NotUsed, PatchUse_Used }, "but if other parts aren't there either, it wasn't used");
    Check(Patches_Check(Pid, { { first, later } })[0] == PatchUse_NotUsed, "a mod doesn't replace its own");
    memset(&g_Memory[Main].Data[0x1000], 0x55, 3);
    Check(Patches_Check(Pid, { { first }, { later } }) == std::vector{ PatchUse_NotUsed, PatchUse_NotUsed }, "nor one that isn't there itself");
    Check(Get({ other }) == PatchUse_OtherVersion, "a patch can be for another version of the game");
    Check(Get({ other, ips }) == PatchUse_Used, "one of several versions is enough");
    Check(Get({}) == PatchUse_None, "a mod without patches is fine");
    const std::string ips32 = Write("8B", "IPS32\x00\x00\x11\x00\x00\x02\xAA\xBB""EEOF"s, ".ips32");
    Check(Get({ ips32 }) == PatchUse_NotUsed, "it reads the longer format too");
    const std::string data = Write("8B", "PATCH\x21\x00\x00\x00\x02\xAA\xBB""EOF"s, ".data.ips");
    Check(Get({ data }) == PatchUse_Unknown, "what isn't code can't be checked");
    Check(Get({ Write("8B", "PATCH\x00\x11"s, ".cut.ips") }) == PatchUse_Unknown, "nor can half a file");
    // it can be opened, but not read
    Check(mkdir(GetPath("8B", ".bad.ips").c_str(), 0700) == 0 && Get({ GetPath("8B", ".bad.ips") }) == PatchUse_Unknown, "nor can one that is broken on the sd card");
    AddModule(Main, CodeSize, 0x8B, 0xFFF4);
    Check(Get({ ips }) == PatchUse_NotUsed, "the id can be anywhere");
    AddModule(Main, CodeSize, 0, 0);
    Check(Get({ other }) == PatchUse_Unknown, "without one it doesn't say that the version is wrong");
    g_Memory.clear();
    AddModule(Small, 0x1000, 0x44, 0);
    Check(Get({ other }) == PatchUse_Unknown, "nor with only the homebrew menu");
    Check(Get({ ips }, Pid + 1) == PatchUse_Unknown, "nor if it can't reach the game");
    Check(g_Open == 0 && g_OpenGames == 0, "nothing stays open");
    Check(!g_WasOpenTooLong, "and it doesn't use the sd card while the game is open");
    if (chdir("/") != 0 || system((std::string("rm -r ") + folder).c_str()) != 0)
        return 1;
    return CheckResult();
}
