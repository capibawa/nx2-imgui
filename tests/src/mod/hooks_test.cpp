// hooks functions of a game, and runs them. the pc can't run the game's code, so this has a small cpu that knows jumps

#include "nx2-imgui/hooks.h"
#include "../../check.h"
#include "link.h"
#include "nx2-imgui/links.h"
#include "nx2-imgui/overlay.h"
#include <kaihen.h>
#include <map>
#include <stdarg.h>
#include <string.h>
#include <string>
#include <sys/mman.h>
#include <vector>

static constexpr u32 Ret = 0xD65F03C0, Other = 0xAA0103E0, Push = 0xA9BF7BFD; // stp x29, x30, [sp, #-16]!
static constexpr u64 Replacement = 0x7100001000;
static constexpr size_t GameSize = 0x4000;

alignas(0x1000) static u32 g_NearGame[GameSize / 4]; // next to the mod
static u32* g_FarGame, *g_Game = g_NearGame;
static std::map<u64, u32> g_ModCode; // what kaihen wrote into it
static std::string g_Log;
static Result g_WriteError;
static bool g_HasSdk = true;
static u32 g_CodePerm = Perm_Rx;
static int g_Opened, g_Closed;

void Overlay_Log(const char* fmt, ...)
{
    char text[128];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    g_Log = text;
}

static Result SmInitialize() { return 0; }
static Result SmGetServiceHandle(Handle* out, const char* name, size_t size)
{
    if (std::string(name, size) != "ldr:ro")
        Check(false, "opens kaihen's service");
    *out = 7;
    g_Opened++;
    return 0;
}
void* Links_Find(const char* name) { return !g_HasSdk ? nullptr : strstr(name, "Handle") != nullptr ? (void*)SmGetServiceHandle : (void*)SmInitialize; }
void serviceCreate(Service*, Handle) {}
void serviceClose(Service*) { g_Closed++; }
Result kaihenAttachProcess(Service*) { return 0; }
static Result g_HenError;
static LinkNotification g_Notification;
Result kaihenOpenHomebrewSession(Service*, Service*) { g_Opened += g_HenError == 0; return g_HenError; }
Result henOpenPlugin(Service*, const HenPluginName* name, Service*)
{
    const bool is_ours = strcmp(name->name, "nx2-imgui") == 0;
    g_Opened += is_ours;
    return is_ours ? 0 : 1;
}
Result serviceDispatchImpl(Service*, u32 id, const void* in, size_t size, void*, size_t, ServiceDispatchParams)
{
    if (id != LinkCommand_Notify || size != sizeof(g_Notification))
        return 1;
    memcpy(&g_Notification, in, size);
    return 0;
}

Result svcQueryMemory(MemoryInfo* out, u32*, u64 address)
{
    const u64 game = (u64)g_Game;
    const MemoryInfo regions[] =
    {
        { 0, game - 0x2000, 0, 0, Perm_None },
        { game - 0x2000, 0x1000, MemType_CodeStatic, 0, Perm_Rx }, // the loader
        { game - 0x1000, 0x1000, MemType_CodeStatic, 0, Perm_R },
        { game, 0x1000, MemType_CodeStatic, 0, g_CodePerm },
        { game + 0x1000, GameSize - 0x1000, MemType_CodeStatic, 0, g_CodePerm }, // changed code
        { game + GameSize, -(game + GameSize), 0, 0, Perm_None },
    };
    for (const MemoryInfo& region : regions)
        if (address - region.addr < region.size)
            *out = region;
    return 0;
}

static bool IsGame(u64 address) { return address - (u64)g_Game < GameSize; }
static u32 Read(u64 address) { return IsGame(address) ? *(const u32*)address : g_ModCode[address]; }

Result kaihenWriteCode(Service*, const KaihenCodeWrite* writes, size_t count, const void* payload, size_t payload_size, u32*)
{
    if (g_WriteError != 0)
        return g_WriteError;
    const u8* data = (const u8*)payload;
    for (size_t i = 0; i < count; i++)
    {
        if (writes[i].flags & KaihenCodeWriteFlag_CheckExpected)
        {
            if (memcmp((const void*)writes[i].address, data, writes[i].size) != 0)
                Check(false, "only replaces the code that was there");
            data += writes[i].size;
        }
        for (u32 at = 0; at < writes[i].size; at += 4, data += 4)
        {
            u32 value;
            memcpy(&value, data, 4);
            const u64 address = writes[i].address + at;
            if (IsGame(address))
                *(u32*)address = value;
            else
                g_ModCode[address] = value;
        }
    }
    if (data != (const u8*)payload + payload_size)
        Check(false, "sends as much as it says");
    return 0;
}

// ---- the cpu

struct Trace
{
    u64              End = 0; // the first address that isn't the game's or the mod's. 0 after a ret
    u64              X0 = 0;
    std::vector<u32> Others;  // what else ran
    bool operator==(const Trace&) const = default;
};

static s64 Signed(u32 code, int first, int bits)
{
    const u32 value = code >> first & ((1u << bits) - 1);
    return (s64)value - (value >> (bits - 1) ? 1ll << bits : 0);
}

static Trace Run(void* function, u64 x0, bool is_equal = false)
{
    Trace trace = { .X0 = x0 };
    u64 x17 = 0;
    for (u64 pc = (u64)function;;)
    {
        if (!IsGame(pc) && g_ModCode.count(pc) == 0)
        {
            trace.End = pc;
            break;
        }
        const u32 code = Read(pc);
        const u64 at = pc;
        pc += 4;
        if (code >> 26 == 5)
            pc = at + Signed(code, 0, 26) * 4;
        else if (code >> 24 == 0x54) // b.eq
            pc = is_equal ? at + Signed(code, 5, 19) * 4 : pc;
        else if (code >> 24 == 0xB4 || code >> 24 == 0xB5) // cbz and cbnz x0
            pc = (trace.X0 == 0) == (code >> 24 == 0xB4) ? at + Signed(code, 5, 19) * 4 : pc;
        else if (code >> 24 == 0x36 || code >> 24 == 0x37) // tbz and tbnz w0
            pc = (trace.X0 >> (code >> 19 & 31) & 1) == (code >> 24 & 1) ? at + Signed(code, 5, 14) * 4 : pc;
        else if ((code & 0x9F00001F) == 0x90000000) // adrp x0
            trace.X0 = (at & ~0xFFFull) + (Signed(code, 5, 19) * 4 + (code >> 29 & 3)) * 0x1000;
        else if ((code & 0xFF00001F) == 0x58000011) // ldr x17
        {
            const u64 from = at + Signed(code, 5, 19) * 4;
            x17 = Read(from) | (u64)Read(from + 4) << 32;
        }
        else if (code == 0xD61F0220) // br x17
            pc = x17;
        else if (code == Ret)
            break;
        else
            trace.Others.push_back(code);
    }
    return trace;
}

// ---- tests

static void FillGame()
{
    // each instruction is another one. the last 64 bytes aren't used
    for (size_t i = 0; i < GameSize / 4; i++)
        g_Game[i] = i < GameSize / 4 - 16 ? 0x91000000 | (u32)i : 0;
}

static void TestInstruction(u32 code, const char* name)
{
    FillGame();
    u32* function = g_Game + 0x800;
    function[0] = code;
    for (const int end : { -0x7F0, 8, 0x700 })
        function[end] = Ret;
    const auto run = [](void* from)
    {
        std::vector<Trace> traces;
        for (const u64 x0 : { 0, 1, 0x100 })
            for (const bool is_equal : { false, true })
                traces.push_back(Run(from, x0, is_equal));
        return traces;
    };
    const std::vector<Trace> before = run(function);
    Hook hook = { function, (void*)Replacement };
    Check(R_SUCCEEDED(Hooks_Install(&hook, 1)) && Run(function, 5) == Trace{ .End = Replacement, .X0 = 5 }, (std::string(name) + ": the game calls the replacement").c_str());
    Check(run(hook.Original) == before, (std::string(name) + ": the original does the same as before").c_str());
}

static void TestInstructions()
{
    TestInstruction(Push, "push");
    TestInstruction(Ret, "ret");
    TestInstruction(0x14000000 | 0x700, "b");
    TestInstruction(0x17FFFFFF & ~0x7EF, "b back");
    TestInstruction(0x54000000 | 0x700 << 5, "b.eq");
    TestInstruction(0xB4000000 | 0x700 << 5, "cbz");
    TestInstruction(0xB5000000 | (0x80000 - 0x7F0) << 5, "cbnz back");
    TestInstruction(0x36000000 | 8 << 19 | 0x700 << 5, "tbz");
    TestInstruction(0x37000000 | (0x4000 - 0x7F0) << 5, "tbnz back");
    TestInstruction(0x90000000 | 1u << 29 | 5 << 5, "adrp");
    TestInstruction(0x90000000 | 3u << 29 | 0x7FFF0 << 5, "adrp back");
}

static void TestErrors()
{
    FillGame();
    u32* function = g_Game + 0x100;
    const auto fails = [&](u32 code, const char* log)
    {
        function[0] = code;
        Hook hooks[] = { { g_Game + 0x200, (void*)Replacement }, { function, (void*)Replacement } };
        const u32 first = g_Game[0x200];
        g_Log.clear();
        return R_FAILED(Hooks_Install(hooks, 2)) && g_Log.find(log) != g_Log.npos && g_Game[0x200] == first && function[0] == code && hooks[0].Original == nullptr;
    };
    Check(fails(0x94000010, "hook 1") && fails(0x10000010, "can't be moved") && fails(0x58000040, "can't be moved"), "replaces nothing if one can't be moved");
    g_WriteError = 0x35C;
    Check(fails(Push, "0x35c"), "says what kaihen says");
    g_WriteError = 0;
    g_HasSdk = false;
    Check(fails(Push, "nn::sm"), "and if the game can't reach it");
    g_HasSdk = true;
    function[0] = Push;
    Hook same[] = { { function, (void*)Replacement }, { function, (void*)Replacement } };
    Check(R_FAILED(Hooks_Install(same, 2)) && function[0] == Push && g_Log.find("hook 1") == 0, "replaces a function only once at a time");
    Check(R_SUCCEEDED(Hooks_Install(same, 1)) && R_FAILED(Hooks_Install(same, 1)) && Run(same[0].Original, 1).Others[0] == Push, "and installs a hook only once");
    Hook hook = { nullptr, (void*)Replacement };
    g_Log = "why";
    Check(R_FAILED(Hooks_Install(&hook, 1)) && g_Log == "why", "keeps the reason why a function wasn't found");
    g_CodePerm = Perm_X;
    Check(fails(Push, "can't read"), "says if the game can't read the function");
    g_CodePerm = Perm_Rx;
}

static void TestTwice()
{
    FillGame();
    u32* function = g_Game + 0x100;
    function[4] = Ret;
    const Trace before = Run(function, 1);
    Hook first = { function, (void*)Replacement }, second = { function, (void*)(Replacement + 0x100) };
    Check(R_SUCCEEDED(Hooks_Install(&first, 1)) && R_SUCCEEDED(Hooks_Install(&second, 1)), "a function can have two hooks");
    Check(Run(function, 1).End == Replacement + 0x100 && Run(second.Original, 1).End == Replacement && Run(first.Original, 1) == before, "and they call each other");
}

static void TestCount(int count)
{
    FillGame();
    std::vector<Hook> hooks;
    for (int i = 0; i < count; i++)
        hooks.push_back({ g_Game + 0x100 + i, (void*)(Replacement + 16 * i) });
    bool is_right = R_SUCCEEDED(Hooks_Install(hooks.data(), count));
    for (int i = 0; i < count && is_right; i++)
        is_right = Run(hooks[i].Function, 1).End == Replacement + 16 * i && Run(hooks[i].Original, 1).Others[0] == (0x91000100u | i);
    Check(is_right, "installs many at once");
    hooks.clear();
    for (int i = 0; i < 129; i++)
        hooks.push_back({ g_Game + 0x400 + i, (void*)Replacement });
    Check(R_FAILED(Hooks_Install(hooks.data(), 129)) && g_Game[0x400] == (0x91000000 | 0x400), "but not too many");
}

static void TestFind()
{
    g_Game = g_NearGame;
    FillGame();
    u32* code = g_Game + 0x300;
    code[0] = Push;
    code[1] = 0x910003FD;
    code[2] = 0x94001234;
    code[3] = Other;
    Check(Code_GetMain().addr == (u64)g_Game && Code_GetMain().size == GameSize, "finds the game's own code");
    Check(Code_At(0xC00, Push) == code && Code_At(0xC00, 0) == code, "finds code by its offset");
    Check(Code_At(0xC04, Push) == nullptr && g_Log.find("910003fd") != g_Log.npos, "unless another instruction is there");
    Check(Code_At(0xC02, 0) == nullptr && Code_At(GameSize, 0) == nullptr, "or none");
    Check(Code_Find("FD 7B BF A9 FD 03 00 91") == code && Code_Find("fd7bbfa9") == code, "finds code by its bytes");
    Check(Code_Find("FD 03 00 91 ?? ?? ?? 94 E0 03") == code + 1, "also if some can change");
    Check(Code_Find("FD 7B BF A9 FD 03 00 92") == nullptr && g_Log.find("0 places") == 0, "says if it's nowhere");
    g_Game[0x500] = Push;
    Check(Code_Find("FD 7B BF A9") == nullptr && g_Log.find("2 places") == 0, "or in two places");
    g_Game[GameSize / 4 - 1] = Other;
    Check(Code_Find("E0 03 01 AA ?? ?? ?? ??") == code + 3, "never looks behind the code");
    const std::string longest(256, '1');
    for (const std::string& text : { std::string(), std::string("F"), std::string("FD 7"), std::string("FD ?"), std::string("XY"), std::string("F D7"), longest + "11" })
        Check(Code_Find(text.c_str()) == nullptr && g_Log.find("pattern") != g_Log.npos, "refuses what isn't a pattern");
    Check(Code_Find(longest.c_str()) == nullptr && g_Log.find("0 places") == 0, "takes long ones");
    g_CodePerm = Perm_X;
    Check(Code_GetMain().addr == (u64)g_Game && Code_GetMain().size == GameSize && Code_At(0xC00, 0) == code, "offsets also work in code that the game can't read");
    Check(Code_At(0xC00, Push) == nullptr && Code_Find("FD 7B BF A9 FD 03 00 91") == nullptr && g_Log.find("can't read") != g_Log.npos, "but nothing is compared there");
    g_CodePerm = Perm_Rx;
}

static void TestNotify()
{
    const int opened = g_Opened;
    Check(R_SUCCEEDED(Overlay_Notify({ .Title = "Item found", .Text = "Lantern" })) && strcmp(g_Notification.Title, "Item found") == 0, "a game can send notifications");
    Check(g_Opened == opened + 3, "through kaihen");
    g_HenError = 0x55;
    const Result no_hen = Overlay_Notify({ .Title = "x" });
    g_HenError = 0;
    g_HasSdk = false;
    const Result no_sdk = Overlay_Notify({ .Title = "x" });
    g_HasSdk = true;
    Check(no_hen == 0x55 && R_FAILED(no_sdk), "and is told if it can't");
}

int main()
{
    TestInstructions();
    TestErrors();
    TestTwice();
    TestCount(100);
    TestFind();
    // more than 128 MB away, so the code goes into the unused end of the game's code. that has space for two hooks here
    g_FarGame = (u32*)((u8*)mmap(nullptr, GameSize + 0x2000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) + 0x2000);
    g_Game = g_FarGame;
    TestInstructions();
    TestErrors();
    TestTwice();
    Hook hook = { g_Game + 0x500, (void*)Replacement };
    Check(R_FAILED(Hooks_Install(&hook, 1)) && g_Log.find("no space") != g_Log.npos, "says if there is no space left");
    TestNotify();
    Check(g_Opened == g_Closed, "closes the services");
    return CheckResult();
}
