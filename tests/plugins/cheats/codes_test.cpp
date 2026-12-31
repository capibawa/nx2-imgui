// cheat codes from a file, run by the helper in a fake game

#include "cheats.h"
#include "../../check.h"
#include "code_list.h"
#include "helper/keys.h"
#include "helper/search.h"
#include "nx2-imgui/overlay.h"
#include <dlfcn.h>
#include <kaihen.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FOLDER "sdmc:/kaihen/contents/0400f2c0115b6000/cheats"
#define SAVED "sdmc:/config/nx2-imgui-cheats/AB02030405060708.txt"

static constexpr u64 Pid = 5;
static constexpr size_t CodeSize = 0x2000;

// the game's own code, and its data right after it
alignas(0x1000) static u8 g_Main[CodeSize + 0x1000], g_Heap[0x1000];
static CheatLink g_Link;
static u64 g_Ns, g_Keys;
static int g_CodeWrites;
static Result g_CodeError;
static u32 g_CodePerm = Perm_Rx;
static bool g_HasBuildId = true;
static int g_FailedWrites;
static u64 g_Updates;
// a jump at 0x400 or 0x404 to code at 0x500 that isn't all from one cheat, or that was changed right after the jump was gone
static bool g_WasIncomplete;
static u64 g_JumpEnd;

void Overlay_Log(const char*, ...) {}
bool Overlay_OpenSdCard() { return true; }
bool Overlay_ReplaceFile(const char* path, const char*, const void* data, size_t size)
{
    FILE* f = fopen(path, "wb");
    return f != nullptr && fwrite(data, 1, size, f) == size && fclose(f) == 0;
}
u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
u64 Keys_Read() { return g_Keys; }

// the sd card is taken out after the first part of a file
static bool g_IsCutOff;
extern "C" size_t fread(void* out, size_t size, size_t count, FILE* f)
{
    static const auto read = (size_t (*)(void*, size_t, size_t, FILE*))dlsym(RTLD_NEXT, "fread");
    const size_t result = read(out, size, count, f);
    if (g_IsCutOff && result != 0)
        close(fileno(f));
    return result;
}

Result svcGetInfo(u64* out, u32 id, Handle, u64)
{
    *out = id == InfoType_ProgramId ? 0x0400f2c0115b6001 : id == InfoType_HeapRegionAddress ? (u64)g_Heap : (u64)g_Main;
    return 0;
}

Result svcQueryMemory(MemoryInfo* out, u32*, u64 address)
{
    const MemoryInfo regions[] =
    {
        { (u64)g_Main, CodeSize, MemType_CodeStatic, 0, g_CodePerm },
        { (u64)g_Main + CodeSize, sizeof(g_Main) - CodeSize, MemType_CodeMutable, 0, Perm_Rw },
        { (u64)g_Heap, sizeof(g_Heap), MemType_Heap, 0, Perm_Rw },
    };
    *out = { 0, ~0ull, 0, 0, 0 };
    for (const MemoryInfo& region : regions)
        if (address - region.addr < region.size)
            *out = region;
    return 0;
}

Result kaihenWriteCode(Service*, const KaihenCodeWrite* writes, size_t count, const void* payload, size_t, u32*)
{
    const u8* data = (const u8*)payload;
    for (size_t i = 0; i < count && g_CodeError == 0; data += writes[i++].size, g_CodeWrites++)
    {
        const auto can_jump = [] { return *(u32*)(g_Main + 0x400) == 0x14000040 || *(u32*)(g_Main + 0x404) == 0x1400003F; };
        const bool could_jump = can_jump();
        memcpy((void*)writes[i].address, data, writes[i].size);
        const u32 first = *(u32*)(g_Main + 0x500);
        bool is_complete = first != 0x77777777;
        for (int j = 0; j < 100; j++)
            is_complete &= *(u32*)(g_Main + 0x500 + j * 8) == first;
        if (could_jump && !can_jump())
            g_JumpEnd = g_Updates;
        g_WasIncomplete |= (can_jump() && !is_complete) || (writes[i].address >= (u64)g_Main + 0x500 && g_JumpEnd == g_Updates);
    }
    return g_CodeError;
}

static void UpdateHelper()
{
    g_Updates++;
    Search_Update(&g_Link);
    // a jump at 0x900, and the instruction behind it
    g_WasIncomplete |= (*(u32*)(g_Main + 0x900) == 0x77777777) != (*(u32*)(g_Main + 0x904) == 0x77777777);
}

Result Game::Open(u64 pid) { return pid == Pid ? 0 : 1; }
void Game::Close() {}
void Game::Disconnect() {}
u64 Game::Find(u64) { return (u64)&g_Link; }
bool Game::Read(u64 address, void* out, size_t size) { memcpy(out, (const void*)address, size); return true; }
bool Game::Write(u64 address, const void* data, size_t size)
{
    if (g_FailedWrites > 0 && g_FailedWrites-- > 0)
        return false;
    memcpy((void*)address, data, size);
    // the helper can look at any time
    UpdateHelper();
    return true;
}
std::vector<GameModule> Game::FindModules() { return { { 0x1000, 0x2000 }, { (u64)g_Main, (u64)g_Main + CodeSize } }; }
std::vector<u8> Game::ReadBuildId(const GameModule& module)
{
    return g_HasBuildId && module.Start == (u64)g_Main ? std::vector<u8>{ 0xAB, 2, 3, 4, 5, 6, 7, 8, 9, 10 } : std::vector<u8>();
}

template<typename T> static T& Data(size_t offset) { return *(T*)(g_Main + CodeSize + offset); }
template<typename T> static T& Code(size_t offset) { return *(T*)(g_Main + offset); }
template<typename T> static T& Heap(size_t offset) { return *(T*)(g_Heap + offset); }

static void Update()
{
    for (int i = 0; i < 2; i++)
    {
        g_Ns += 3000000000;
        Cheats_Update(Pid);
        UpdateHelper();
    }
}

static void WriteCheats(const char* text)
{
    if (FILE* f = fopen(FOLDER "/AB02030405060708.txt", "wb"))
    {
        fputs(text, f);
        fclose(f);
    }
}

static void RestartPlugin()
{
    Cheats_Update(0);
    Update();
    CodeList_Read();
}

static void RestartGame()
{
    g_Link = { .Magic = CheatMagic, .Version = CheatVersion };
    memset(g_Main + CodeSize, 0, sizeof(g_Main) - CodeSize);
    RestartPlugin();
}

static void Turn(const char* name, bool is_on)
{
    const auto& cheats = CodeList_Get().Cheats;
    for (size_t i = 0; i < cheats.size(); i++)
        if (cheats[i].Name == name)
            CodeList_SetOn(i, is_on);
    Update();
}

static bool IsOn(const char* name)
{
    for (const ListedCheat& cheat : CodeList_Get().Cheats)
        if (cheat.Name == name)
            return cheat.IsOn;
    return false;
}

// the only cheat, still off
static void Load(const std::string& codes)
{
    WriteCheats(("[test]\n" + codes).c_str());
    RestartPlugin();
    Update();
    memset(g_Main, 0, sizeof(g_Main));
    memset(g_Heap, 0, sizeof(g_Heap));
    for (u32 i = 0; i < 8; i++)
        Data<u32>(0x40 + i * 4) = 0x11111111 * (i + 1);
}

static void Run(const std::string& codes)
{
    Load(codes);
    Turn("test", true);
}

static void TestFile()
{
    WriteCheats("\xEF\xBB\xBF" "Some text by someone\r\n[Credits]\r\n[--SectionStart:Items--]\n00000000 00000000 00000000\n"
        "{Master}\n04000000 00002000 00000001\n[Money [max]]\r\n\r\n  04000000 00002010 \t0000270f\r\n[Wrong]\n04000000 0000201 1\n[Cut off]\n04000000 00002010\n"
        "[Unknown]\nB4000000 00002010 00000001\n[Two] 04000000 00002014 00000002\n04000000 00002018 00000003");
    RestartPlugin();
    const auto& cheats = CodeList_Get().Cheats;
    Check(CodeList_Get().Path == "/kaihen/contents/0400f2c0115b6000/cheats/AB02030405060708.txt", "the file is named after the build id");
    Check(cheats.size() == 6 && cheats[0].IsMaster && cheats[1].Name == "Money [max]" && cheats[1].Words.size() == 3 && cheats[1].Words[2] == 9999 && cheats[5].Words.size() == 6,
        "it reads names and codes, and skips titles");
    Check(cheats[1].IsValid && !cheats[2].IsValid && !cheats[3].IsValid && !cheats[4].IsValid && cheats[5].IsValid, "cheats with mistakes don't break the others");

    Update();
    Check(Data<u32>(0) == 0 && Data<u32>(0x10) == 0, "all are off at first");
    Turn("Money [max]", true);
    Check(Data<u32>(0x10) == 9999 && Data<u32>(0) == 1 && Data<u32>(0x14) == 0, "one that is on runs, and the master code with it");
    Data<u32>(0x10) = 5;
    Update();
    Check(Data<u32>(0x10) == 9999, "all the time");
    RestartPlugin();
    Check(IsOn("Money [max]") && !IsOn("Two"), "after a restart of the plugin, it knows which are on");
    Turn("Money [max]", false);
    Data<u32>(0) = 0;
    Update();
    Check(Data<u32>(0) == 0, "the master code goes off with the last one");
    Turn("Money [max]", true);
    g_FailedWrites = 2;
    Turn("Two", true);
    Turn("Money [max]", false);
    Data<u32>(0x10) = 5;
    Update();
    Check(Data<u32>(0x10) == 5 && Data<u32>(0x18) == 3, "they can be turned off one by one");

    WriteCheats("[New]\n04000000 00002010 00000001\n[Two]\n04000000 00002014 00000002\n04000000 00002018 00000003\n");
    CodeList_Read();
    Update();
    Data<u32>(0x18) = 0;
    Update();
    Check(cheats.size() == 2 && IsOn("Two") && Data<u32>(0x18) == 3, "they stay on if others in the file are changed");
    WriteCheats("[New]\n04000000 00002010 00000001\n[Two]\n04000000 00002014 00000002\n04000000 00002018 00000004\n");
    CodeList_Read();
    Update();
    Data<u32>(0x14) = 0;
    Update();
    Check(!IsOn("Two") && Data<u32>(0x14) == 0, "one that is changed itself is off");
    WriteCheats("[Same]\n04000000 00002010 00000001\n[Same]\n04000000 00002010 00000001\n");
    RestartPlugin();
    CodeList_SetOn(1, true);
    Update();
    RestartPlugin();
    const bool is_one_on = cheats[0].IsOn != cheats[1].IsOn;
    CodeList_SetOn(cheats[1].IsOn, false);
    Update();
    RestartPlugin();
    Data<u32>(0x10) = 0;
    Update();
    Check(is_one_on && !IsOn("Same") && Data<u32>(0x10) == 0, "if the same one is in the file twice, it can be turned off again");
    WriteCheats("[New]\n04000000 00002010 00000001\n");
    CodeList_Read();
    Turn("New", true);
    WriteCheats("only text");
    CodeList_Read();
    const bool has_file = CodeList_Get().HasFile;
    unlink(FOLDER "/AB02030405060708.txt");
    CodeList_Read();
    Update();
    Data<u32>(0x10) = 0;
    Update();
    Check(cheats.empty() && has_file && !CodeList_Get().HasFile && !CodeList_Get().HasError && Data<u32>(0x10) == 0, "without the file, nothing runs");
    mkdir(FOLDER "/AB02030405060708.txt", 0700);
    CodeList_Read();
    Check(CodeList_Get().HasError, "a file that can't be read isn't the same as none");
    rmdir(FOLDER "/AB02030405060708.txt");
    g_HasBuildId = false;
    RestartPlugin();
    Check(CodeList_Get().Path.empty() && cheats.empty(), "a game without a build id has no codes");
    g_HasBuildId = true;

    std::string text;
    for (const char* name : { "[a]\n", "[b]\n" })
    {
        text += name;
        for (int i = 0; i < CheatWordCount / 2; i++)
            text += "20000000\n";
    }
    WriteCheats(text.c_str());
    RestartPlugin();
    Check(CodeList_SetOn(0, true) && !CodeList_SetOn(1, true) && IsOn("a") && !IsOn("b"), "too many can't be turned on");
}

static void TestSaving()
{
    const std::string text = "{Master}\n04000000 00002000 00000001\n[a]\n04000000 00002010 00000001\n[b]\n04000000 00002014 00000002\n[c]\n04000000 00002018 00000003\n[Same]\n04000000 0000201C 00000004\n[Same]\n04000000 0000201C 00000004\n";
    const CodeList& list = CodeList_Get();
    const auto are_saved = [&](const std::vector<size_t>& wanted) { return list.Saved == wanted; };
    WriteCheats(text.c_str());
    RestartGame();
    Turn("a", true);
    Turn("b", true);
    RestartGame();
    Check(are_saved({}) && !IsOn("a"), "nothing is saved by itself");
    Turn("a", true);
    Turn("b", true);
    Check(!list.IsSaved && CodeList_Save() && list.IsSaved && are_saved({ 1, 2 }), "those that are on can be saved");
    RestartPlugin();
    Check(IsOn("a") && IsOn("b") && list.IsSaved && are_saved({ 1, 2 }), "after a restart of the plugin, it knows that they are saved");
    RestartGame();
    Check(!IsOn("a") && !IsOn("b") && !list.IsSaved && are_saved({ 1, 2 }) && Data<u32>(0x10) == 0, "after a restart of the game, they are off until they are loaded");
    Turn("a", true);
    Turn("c", true);
    const bool ok = CodeList_Load();
    Update();
    Check(ok && IsOn("a") && IsOn("b") && !IsOn("c") && list.IsSaved && Data<u32>(0) == 1 && Data<u32>(0x10) == 1 && Data<u32>(0x14) == 2, "loading turns them on, and the others off");
    Turn("a", false);
    RestartGame();
    Check(are_saved({ 1, 2 }), "what is changed after that isn't saved");

    CodeList_SetOn(5, true);
    CodeList_Save();
    Check(list.IsSaved, "if the same one is in the file twice, either can be saved");
    RestartGame();
    CodeList_Load();
    Check(list.IsSaved && list.Cheats[4].IsOn != list.Cheats[5].IsOn, "and only one is loaded");
    Turn("a", true);
    CodeList_Save();
    std::string changed = text;
    changed.replace(changed.find("00002010 00000001"), 17, "00002010 00000009");
    WriteCheats(changed.c_str());
    RestartGame();
    Check(are_saved({ 4 }), "one that is changed in the file isn't loaded");

    rename(SAVED, SAVED ".tmp");
    RestartGame();
    Check(are_saved({ 4 }), "they aren't lost if saving was cut off");
    unlink(SAVED ".tmp");

    const auto get_large = [](const char* start, int count)
    {
        std::string large = start;
        for (int i = 0; i < count; i++)
            large += "20000000\n";
        return large;
    };
    const std::string a = get_large("[a]\n", CheatWordCount / 2), b = "[b]\n04000000 00002014 00000002\n";
    WriteCheats((a + b).c_str());
    RestartGame();
    Turn("a", true);
    CodeList_Save();
    Turn("a", false);
    Turn("b", true);
    WriteCheats((get_large("{Master}\n", CheatWordCount / 2) + a + b).c_str());
    CodeList_Read();
    const bool was_on = IsOn("b");
    Check(!CodeList_Load() && !IsOn("a") && IsOn("b") == was_on && are_saved({ 1 }), "if they don't fit anymore, nothing changes");
    unlink(SAVED);
    RestartGame();
}

static void WriteSaved(const char* path, const std::string& text)
{
    if (FILE* f = fopen(path, "wb"))
    {
        fwrite(text.data(), 1, text.size(), f);
        fclose(f);
    }
}

// empty if there's none
static std::string ReadText(const char* path)
{
    std::string text;
    if (FILE* f = fopen(path, "rb"))
    {
        char part[0x1000];
        while (const size_t size = fread(part, 1, sizeof(part), f))
            text.append(part, size);
        fclose(f);
    }
    return text;
}

static void TestDamagedSaves()
{
    const CodeList& list = CodeList_Get();
    WriteCheats("[a]\n04000000 00002010 00000001\n[b]\n04000000 00002014 00000002\n");
    RestartGame();
    Turn("a", true);
    CodeList_Save();
    const std::string valid = ReadText(SAVED), id = valid.substr(0, 8);
    // with only b on. neither saving nor loading may do anything
    const auto is_protected = [&](const char* path, const std::string& text)
    {
        const bool is_blocked = !CodeList_Save() && !CodeList_Load();
        Update();
        return is_blocked && ReadText(path) == text && list.Saved.empty() && !IsOn("a") && IsOn("b") && Data<u32>(0x14) == 2;
    };
    const auto start = [&]
    {
        RestartGame();
        Turn("b", true);
    };

    static constexpr struct { const char *Text, *Name; int Line; } endings[] =
    {
        { "damaged\n",       "text after a valid id",        2 },
        { "0123ABC\n",       "an id that is cut off",        2 },
        { "0123ABC",         "one that is cut off at the end of the file", 2 },
        { "\r\n123456789\n", "an id with too many digits",   3 },
        { "0x123456\n",      "a prefix",                     2 },
        { "-1234567\n",      "a sign",                       2 },
        { " 1234567\n",      "a space",                      2 },
        { "01234567 89ABCDEF\n", "another id in the same line", 2 },
    };
    for (const auto& ending : endings)
    {
        const std::string text = valid + ending.Text;
        WriteSaved(SAVED, text);
        start();
        char name[128];
        snprintf(name, sizeof(name), "a selection isn't used in part or replaced if there is %s", ending.Name);
        Check(is_protected(SAVED, text) && list.SavedState == SaveState_Invalid && list.InvalidLine == ending.Line, name);
    }
    const std::string zeros = valid + std::string(9, 0);
    WriteSaved(SAVED, zeros);
    start();
    Check(is_protected(SAVED, zeros) && list.SavedState == SaveState_Invalid, "or if the end of it is only zeros");
    WriteSaved(SAVED, zeros);
    WriteSaved(SAVED ".tmp", valid);
    start();
    Check(is_protected(SAVED, zeros) && ReadText(SAVED ".tmp") == valid && list.SavedPath == "/config/nx2-imgui-cheats/AB02030405060708.txt", "a file that is left from saving isn't used in place of a damaged one");

    CodeList_RetrySaved();
    Check(is_protected(SAVED, zeros), "trying again changes nothing if it's still damaged");
    WriteSaved(SAVED, id + "\r\n\r\n" + id + "\r\nABCDEF01");
    CodeList_Read();
    CodeList_RetrySaved();
    Update();
    Check(list.SavedState == SaveState_Loaded && list.Saved == std::vector<size_t>{ 0 } && !IsOn("a") && IsOn("b"),
        "once it's corrected, it's there without a restart, but not turned on. ids can be there twice or be of cheats that are gone, and lines can end like on a pc");
    Check(CodeList_Load() && IsOn("a") && !IsOn("b") && CodeList_Save() && ReadText(SAVED) == valid, "then loading and saving work again");
    unlink(SAVED ".tmp");

    unlink(SAVED);
    mkdir(SAVED, 0700);
    WriteSaved(SAVED ".tmp", valid);
    start();
    Check(is_protected(SAVED ".tmp", valid) && list.SavedState == SaveState_ReadError && list.SavedPath == "/config/nx2-imgui-cheats/AB02030405060708.txt", "one that can't be read isn't taken for a missing one");
    rmdir(SAVED);
    CodeList_RetrySaved();
    Check(list.SavedState == SaveState_Loaded && list.Saved == std::vector<size_t>{ 0 }, "without it, the one that is left from saving is used");
    WriteSaved(SAVED ".tmp", valid + "0123");
    start();
    Check(is_protected(SAVED ".tmp", valid + "0123") && access(SAVED, F_OK) != 0 && list.InvalidLine == 2 && list.SavedPath == "/config/nx2-imgui-cheats/AB02030405060708.txt.tmp", "but not if that is damaged too");
    unlink(SAVED ".tmp");

    // larger than what is read at once, and whole lines until there
    std::string large;
    while (large.size() < 0x4000)
        large += valid;
    WriteSaved(SAVED, large);
    RestartGame();
    Turn("b", true);
    const bool is_large_fine = list.SavedState == SaveState_Loaded;
    g_IsCutOff = true;
    CodeList_RetrySaved();
    g_IsCutOff = false;
    Check(is_large_fine && is_protected(SAVED, large) && list.SavedState == SaveState_ReadError, "one that can only be read in part isn't used");
    unlink(SAVED);

    CodeList_RetrySaved();
    const bool is_missing = list.SavedState == SaveState_Missing && list.Saved.empty();
    Check(is_missing && CodeList_Save() && list.SavedState == SaveState_Loaded && list.Saved == std::vector<size_t>{ 1 }, "without any file, a new selection can be saved");
    unlink(SAVED);
    RestartGame();
}

static void TestMemory()
{
    Run("01000000 00002000 000000AB\n02000000 00002002 0000CDEF\n08000000 00002008 01234567 89ABCDEF");
    Check(Data<u32>(0) == 0xCDEF00AB && Data<u64>(8) == 0x0123456789ABCDEF, "it writes numbers of each size");
    Run("04100000 00000010 00000007\n400A0000 00000000 00000020\n041A0000 00000004 00000008");
    Check(Heap<u32>(0x10) == 7 && Heap<u32>(0x24) == 8, "to the heap, and with a register added");

    Load("580F0000 00002020\n580F1000 00000008\n780F0000 00000014\n640F0000 00000000 000003E7");
    Heap<u64>(0x108) = (u64)&Heap<u8>(0x200);
    Data<u64>(0x20) = (u64)&Heap<u8>(0x100);
    Turn("test", true);
    Check(Heap<u32>(0x214) == 999, "it follows pointers");
    Data<u64>(0x20) = 0;
    Heap<u32>(0x214) = 1;
    Update();
    Check(Heap<u32>(0x214) == 1, "one that isn't there yet does no harm");

    Run("54000000 00002040\n54010000 00002044\nA4000400 00002000\nA4100410 00000000\n400B0000 00000000 00000080\nA40B1310\nA41B0310\n400C0000 00000000 00000200\nA40C0510 00000008");
    Check(Data<u32>(0) == 0x11111111 && Heap<u32>(0) == 0x22222222, "it writes registers");
    Check(Heap<u32>(0x80) == 0x11111111 && Heap<u32>(0x84) == 0x22222222, "and can go to the next address");
    Check(Heap<u32>(0x208) == 0x11111111, "with an offset and a register");
}

static void TestEndless()
{
    WriteCheats("[Endless]\n30010000 00000002\n40010000 00000000 00000009\n31010000\n[Good]\n04000000 00002010 00000007");
    RestartPlugin();
    Turn("Good", true);
    const bool is_fine = g_Link.Status.StoppedId == 0;
    Turn("Endless", true);
    Data<u32>(0x10) = 0;
    Update();
    Check(is_fine && Data<u32>(0x10) == 7 && g_Link.Status.StoppedId == CodeList_Get().Cheats[0].Id, "it says which one doesn't end, and the ones after it still run");
    Turn("Endless", false);
    Check(g_Link.Status.StoppedId == 0, "until it's turned off");
}

static void TestConditions()
{
    // larger than, with an else
    static constexpr char text[] = "14010000 00002040 %08X\n04000000 00002000 00000001\n14050000 00002044 00000000\n04000000 00002004 00000001\n21000000\n04000000 00002008 00000001\n"
        "20000000\n21000000\n04000000 0000200C 00000001\n20000000\n04000000 00002010 00000001";
    char codes[512];
    snprintf(codes, sizeof(codes), text, 0x11111110);
    Run(codes);
    Check(Data<u32>(0) == 1 && Data<u32>(4) == 0 && Data<u32>(8) == 1 && Data<u32>(0xC) == 0 && Data<u32>(0x10) == 1, "conditions can be inside of others");
    snprintf(codes, sizeof(codes), text, 0x11111111);
    Run(codes);
    Check(Data<u32>(0) == 0 && Data<u32>(4) == 0 && Data<u32>(8) == 0 && Data<u32>(0xC) == 1 && Data<u32>(0x10) == 1, "and the other way around");
    Run("40010000 00000000 00000005\nC0431400 00000006\n04000000 00002000 00000001\n20000000\nC0461400 00000005\n04000000 00002004 00000001\n20000000\nC0451000 00002040\n04000000 00002008 00000001\n20000000");
    Check(Data<u32>(0) == 1 && Data<u32>(4) == 0 && Data<u32>(8) == 0, "with registers");
    Run("400E0000 00000000 00002000\n300A0000 00000004\n040E0000 00000000 00000009\n780E0000 00000008\n310A0000\n04000000 00002070 00000001");
    Check(Data<u32>(0) == 9 && Data<u32>(0x18) == 9 && Data<u32>(4) == 0 && Data<u32>(0x20) == 0 && Data<u32>(0x70) == 1, "loops");
    Run("30010000 00000002\n40010000 00000000 00000009\n31010000\n04000000 00002000 00000001");
    Check(Data<u32>(0) == 0, "one without an end stops too");
    TestEndless();

    Run("80000003\n04000000 00002000 00000001\n20000000\nC4000000 00000001 00000000\n94010100 00000001\n54020000 00002004\n94022010\n04000000 00002008 00000001\n20000000");
    g_Keys = HidNpadButton_A;
    Update();
    Check(Data<u32>(0) == 0, "both buttons have to be down");
    g_Keys = HidNpadButton_A | HidNpadButton_B;
    Update();
    Check(Data<u32>(0) == 1, "and then it runs");
    g_Keys = 0x100000000;
    UpdateHelper();
    const bool runs = Data<u32>(8) == 1;
    Data<u32>(8) = 0;
    UpdateHelper();
    const bool runs_again = Data<u32>(8) == 1;
    g_Keys = 0;
    UpdateHelper();
    g_Keys = 0x100000000;
    UpdateHelper();
    Check(runs && !runs_again && Data<u32>(8) == 1, "some run once each time a button is pressed");
    g_Keys = 0;
}

static void TestMath()
{
    Run("40010000 00000000 00000064\n40020000 00000000 00000007\n94131020\nA4300400 00002000\n94241100 00000003\nA4400400 00002004\n91051100 000000FF\nA4500400 00002008\n74013000 00000002\nA4100400 0000200C\n"
        "C1080110\nC1090800\nA4900400 00002010\nC1090030\nA4900400 00002014");
    Check(Data<u32>(0) == 93 && Data<u32>(4) == 300 && Data<u32>(8) == 99, "it calculates, in the size of the code");
    Check(Data<u32>(0xC) == 400 && Data<u32>(0x10) == 400 && Data<u32>(0x14) == 0, "with the older code for it, and saved registers");
    Run("40010000 00000000 3FC00000\n40020000 00000000 40000000\n94C31020\nA4300400 00002000\n94D31020\nA4300400 00002004\n");
    Check(Data<float>(0) == 3.0f && Data<float>(4) == 0.75f, "decimal numbers");
}

static void TestCode()
{
    const auto get_error = [] { return g_Link.Status.CodesError; };
    WriteCheats("[a]\n04000000 00000100 D503201F\n08000000 0000010C 11111111 22222222\n[b]\n02000000 00000200 0000ABCD\n[c]\n80000001\n04000000 00000300 00000001\n20000000");
    memset(g_Main, 0x77, sizeof(g_Main));
    RestartPlugin();
    g_CodeWrites = 0;
    Turn("a", true);
    Turn("b", true);
    Check(Code<u32>(0x100) == 0xD503201F && Code<u32>(0x10C) == 0x22222222 && Code<u32>(0x110) == 0x11111111 && Code<u32>(0x200) == 0x7777ABCD && Code<u32>(0x104) == 0x77777777, "kaihen changes the game's code");
    const int writes = g_CodeWrites;
    Update();
    Check(writes == 3 && g_CodeWrites == writes, "only once, and what belongs together at once");
    RestartPlugin();
    Turn("a", false);
    Check(Code<u32>(0x100) == 0x77777777 && Code<u32>(0x10C) == 0x77777777 && Code<u32>(0x110) == 0x77777777 && Code<u32>(0x200) == 0x7777ABCD && g_CodeWrites == writes + 2, "a cheat that is turned off gives it back");
    Turn("b", false);
    Turn("c", true);
    const bool waits = Code<u32>(0x300) == 0x77777777;
    g_Keys = 1;
    Update();
    g_Keys = 0;
    Update();
    Check(waits && Code<u32>(0x300) == 1 && Code<u32>(0x200) == 0x77777777, "with a button, it stays changed");
    Turn("a", true);
    Check(Code<u32>(0x300) == 1, "also when another cheat is turned on");
    Turn("a", false);
    Turn("c", false);
    Check(Code<u32>(0x300) == 0x77777777, "until it's turned off");

    g_CodeError = 0x1234;
    Turn("a", true);
    Check(get_error() == 0x1234 && Code<u32>(0x100) == 0x77777777, "it says why it can't");
    Turn("a", false);
    Check(get_error() == 0, "but not without any codes");
    g_CodeError = 0;
    g_CodePerm = Perm_X;
    Turn("a", true);
    Check(get_error() != 0 && Code<u32>(0x100) == 0x77777777, "also if the game can't read its own code");
    Turn("a", false);
    Check(get_error() == 0, "until the cheat is off");
    g_CodePerm = Perm_Rx;

    // with other instructions between them, so that it can't be written at once
    std::string code;
    char line[40];
    for (int i = 0; i < 100; i++)
    {
        snprintf(line, sizeof(line), "04000000 %08X D503201F\n", 0x500 + i * 8);
        code += line;
    }
    static constexpr char jump[] = "04000000 00000400 14000040\n";
    for (const std::string& codes : { code + jump, jump + code })
    {
        WriteCheats(("[jump]\n" + codes).c_str());
        RestartPlugin();
        Turn("jump", true);
        const bool was_on = Code<u32>(0x400) == 0x14000040;
        Turn("jump", false);
        Check(was_on && Code<u32>(0x400) == 0x77777777 && !g_WasIncomplete, "the game never jumps into code that is only there in part");
    }

    WriteCheats(("[jump]\n" + code + jump + "[other]\n" + code + "04000000 00000404 1400003F\n").c_str());
    RestartPlugin();
    Turn("jump", true);
    Turn("other", true);
    Turn("other", false);
    Check(Code<u32>(0x400) == 0x14000040 && Code<u32>(0x404) == 0x77777777 && Code<u32>(0x500) == 0xD503201F && !g_WasIncomplete, "code that another cheat needs too stays");
    Turn("jump", false);

    std::string code2 = code;
    for (size_t i = 0; (i = code2.find("D503201F", i)) != std::string::npos;)
        code2.replace(i, 8, "D503203F");
    WriteCheats(("[x2]\n" + code + jump + "[x4]\n" + code2 + jump).c_str());
    RestartPlugin();
    Turn("x2", true);
    Turn("x4", true);
    const bool is_changed = Code<u32>(0x400) == 0x14000040 && Code<u32>(0x500) == 0xD503203F;
    Turn("x4", false);
    Check(is_changed && Code<u32>(0x400) == 0x14000040 && Code<u32>(0x500) == 0xD503201F && !g_WasIncomplete, "two variants of a cheat can be on at once");
    Turn("x2", false);
    Check(Code<u32>(0x400) == 0x77777777 && Code<u32>(0x500) == 0x77777777, "and nothing stays of them");

    WriteCheats("[hold]\n80000001\n04000000 00000A00 D503201F\n08000000 00000900 D503201F 14000040\n20000000\n[other]\n04000000 00000A00 D503201F\n04000000 00000910 1400003C\n"
                "[x2]\n04000000 00000300 00000002\n[x4]\n04000000 00000300 00000004\n"
                "[y2]\n04000000 00000A00 D503201F\n08000000 00000900 1400003F 52800041\n[y4]\n04000000 00000A00 D503201F\n08000000 00000900 1400003F 52800081\n");
    RestartPlugin();
    Turn("hold", true);
    const auto press = [] { g_Keys = 1; Update(); g_Keys = 0; Update(); return Code<u32>(0x900) == 0x14000040 && Code<u32>(0xA00) == 0xD503201F; };
    const bool is_on = press();
    Turn("other", true);
    Turn("other", false);
    Check(is_on && Code<u32>(0x900) == 0x77777777 && Code<u32>(0xA00) == 0x77777777 && press(), "code that is gone with another cheat isn't used anymore, until the button is pressed again");
    g_CodeWrites = 0;
    Turn("x2", true);
    Turn("x4", true);
    Check(Code<u32>(0x300) == 4 && g_CodeWrites == 2, "a single instruction can change without the other cheats");
    Turn("x4", false);
    Turn("x2", false);
    Turn("hold", false);
    Turn("y2", true);
    Turn("y4", true);
    Turn("y4", false);
    Turn("y2", false);
    Check(Code<u32>(0x900) == 0x77777777 && !g_WasIncomplete, "a jump goes together with what is changed next to it");

    WriteCheats("[a]\n02000000 00000100 00001111\n[b]\n02000000 00000102 00002222\n[hold]\n80000001\n04000000 00000300 00000001\n20000000\n[other]\n04000000 00000308 00000001\n");
    RestartPlugin();
    Turn("a", true);
    Turn("b", true);
    Turn("a", false);
    Check(Code<u32>(0x100) == 0x22227777, "two cheats can change parts of the same instruction");
    Turn("hold", true);
    press();
    Turn("other", true);
    Check(Code<u32>(0x300) == 1, "and the others only start again once");
    Turn("other", false);
    Turn("hold", false);
    Turn("b", false);

    WriteCheats("[a]\n04000000 00000100 D503201F\n[many]\n04000000 00000200 D503201F\n400E0000 00000000 00000400\n30010000 00000400\nA40E1300\n31010000\n");
    RestartPlugin();
    Turn("a", true);
    Turn("many", true);
    const bool is_unused = R_FAILED(get_error()) && Code<u32>(0x200) == 0x77777777;
    Turn("a", false);
    Turn("a", true);
    Check(is_unused && Code<u32>(0x200) == 0x77777777, "one with too many changes isn't used in part");
    Turn("many", false);
    Check(get_error() == 0 && Code<u32>(0x100) == 0xD503201F, "the others work again without it");
    Turn("a", false);
}

int main()
{
    char folder[] = "/tmp/codes_test.XXXXXX";
    if (mkdtemp(folder) == nullptr || chdir(folder) != 0)
        return 1;
    for (const char* path : { "sdmc:", "sdmc:/kaihen", "sdmc:/kaihen/contents", "sdmc:/kaihen/contents/0400f2c0115b6000", FOLDER })
        mkdir(path, 0700);
    g_Link = { .Magic = CheatMagic, .Version = CheatVersion };
    TestFile();
    TestSaving();
    TestDamagedSaves();
    TestMemory();
    TestConditions();
    TestMath();
    TestCode();
    return CheckResult();
}
