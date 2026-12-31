// presses the buttons of the mod menu, with a folder on the pc. the thread runs once for each picture

#include "../../check.h"
#define main RunPlugin
#include "../../../plugins/mods/main.cpp"
#undef main
#include "../../../plugins/mods/manager.cpp"
#include "imgui_internal.h"
#include "sd_card.h"
#include "ui.h"
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static constexpr u64 Id = 0x0400f2c0115b6000, OtherId = 0x0100000000010000;
#define GAME "sdmc:/kaihen/contents/0400f2c0115b6000"

static u64               g_Ns = 1000000000;
static u64               g_Program; // 0 when no game runs
static HenLayeredFsPhase g_Phase = HenLayeredFsPhase_Ready;
static HenApplicationLaunchStatus g_Launch;
static bool              g_IsThreadStuck, g_IsPmBroken;
static u64               g_StartsAtSave; // the game that is started when something is saved, or 0

u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
void svcSleepThread(s64) {}
Result threadCreate(Thread*, ThreadFunc, void*, void*, size_t, int, int) { return 0; }
Result threadStart(Thread*) { return 0; }
Result threadClose(Thread*) { return 0; }
Result fsInitialize() { return 0; }
void fsExit() {}
Result fsdevMountSdmc() { return 0; }
Result fsdevGetLastResult() { return 0; }
Result fsdevCommitDevice(const char*)
{
    if (g_StartsAtSave != 0)
    {
        g_Program = std::exchange(g_StartsAtSave, 0);
        g_Ns += 1000000000;
    }
    return 0;
}
Result fsdevUnmountAll() { return 0; }
static int g_PmFailures; // before it works again
Result pmdmntInitialize() { return g_PmFailures > 0 && g_PmFailures-- > 0 ? 1 : 0; }
void pmdmntExit() {}
Result pmdmntGetApplicationProcessId(u64* out) { *out = 80; return g_IsPmBroken ? 1 : g_Program != 0 ? 0 : MAKERESULT(15, 1); }
Result pmdmntGetProgramId(u64* out, u64) { *out = g_Program; return 0; }
void serviceClose(Service*) {}
Result Link_OpenHen(Service*) { return 0; }
Result henGetLayeredFsStatus(Service*, HenLayeredFsStatus* out) { out->phase = g_Phase; return 0; }
Result henGetApplicationLaunchStatus(Service*, HenApplicationLaunchStatus* out) { *out = g_Launch; return 0; }
Result Overlay_Run(const OverlayInfo&) { return 0; }
static int g_Backs;
void Overlay_GoBack() { g_Backs++; }
static PatchUse g_PatchUse;
std::vector<PatchUse> Patches_Check(u64, const std::vector<std::vector<std::string>>& mods)
{
    std::vector<PatchUse> uses;
    for (const std::vector<std::string>& patches : mods)
        uses.push_back(patches.empty() ? PatchUse_None : g_PatchUse);
    return uses;
}
static void OpenMenu();
static bool g_ReopensAtName; // the menu, while something is read
std::string GetGameName(u64 id)
{
    if (std::exchange(g_ReopensAtName, false))
    {
        g_Ns += 5000000000;
        OpenMenu();
    }
    return id == Id ? "First" : "Second";
}

static void Write(const std::string& path, const std::string& text = "")
{
    for (size_t slash = path.find('/'); slash != std::string::npos; slash = path.find('/', slash + 1))
        mkdir(path.substr(0, slash).c_str(), 0700);
    FILE* f = fopen(path.c_str(), "w");
    fputs(text.c_str(), f);
    fclose(f);
}
// one of these counts since the console started, the others are for this start only
static void StartGame(u64 program_id, u32 files, u32 route, Result result = 0)
{
    const u32 published = g_Launch.overlay_published + (route != 0 && R_SUCCEEDED(result));
    g_Launch = { program_id, result, files, published, route };
}
static bool Exists(const char* path) { return access(path, F_OK) == 0; }

static ImGuiWindow* GetWindow(const char* name)
{
    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
        if (strncmp(window->Name, name, strlen(name)) == 0)
            return window;
    return nullptr;
}

static bool g_HasFlashed; // the menu had the size of another page
static void Frame(const InputState& in)
{
    g_Ns += 50000000;
    if (!g_IsThreadStuck)
        RunOnce();
    Ui_Draw(in, { .Width = 1920, .Height = 1080 }, DrawMenu);
    g_HasFlashed |= Ui_HasOldSizes() || GetWindow("Mods")->Hidden;
    for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
        texture->SetStatus(ImTextureStatus_OK);
}

static void Frames(int count)
{
    while (count-- > 0)
        Frame({});
}

static void Close()
{
    Manager_Close();
    g_Ns += 5000000000;
    for (int i = 0; i < 5; i++)
        RunOnce();
}

static void Open()
{
    OpenMenu();
    Frames(4);
}

static void Reopen()
{
    Close();
    Open();
}

static ImGuiWindow* GetList()
{
    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
        if (window->Active && strncmp(window->Name, "Mods/", 5) == 0)
            return window;
    return nullptr;
}

static void Press(ImGuiID row, const char* label)
{
    ImGui::ActivateItemByID(ImHashStr(label, 0, row));
    Frames(4);
}
static void Switch(const char* mod) { Press(ImHashStr(mod, 0, GetList()->ID), "row"); }
static void PressMain(const char* label) { Press(GetWindow("Mods")->ID, label); }
static void PressRow(const char* row, const char* label) { Press(ImHashStr(row, 0, GetList()->ID), label); }
static void OpenGame(u64 id)
{
    const void* pointer = (const void*)id;
    Press(ImHashData(&pointer, sizeof(pointer), GetList()->ID), "row");
}

static void PressButton(u64 button)
{
    Frame({ .Buttons = button });
    Frames(4);
}

static bool HasFocus(const char* row, const char* label) { return ImGui::GetFocusID() == ImHashStr(label, 0, ImHashStr(row, 0, GetList()->ID)); }

static std::string GetText(const char* name)
{
    const Manager& m = g_Manager;
    for (size_t i = 0; i < m.Game.Mods.size(); i++)
        if (m.Game.Mods[i].Name == name)
            return GetStateText(m, i).Text;
    return "";
}

static bool IsOn(const std::string& mod)
{
    const std::vector<Mod>& mods = g_Manager.Game.Mods;
    return std::any_of(mods.begin(), mods.end(), [&](const Mod& other) { return other.Name == mod && other.IsWanted; });
}

static int CountOn()
{
    const std::vector<Mod>& mods = g_Manager.Game.Mods;
    return std::count_if(mods.begin(), mods.end(), [](const Mod& mod) { return mod.IsWanted; });
}

static void TestPages(const Manager& m)
{
    Reopen();
    g_IsThreadStuck = true;
    OpenGame(Id);
    Check(m.IsRead && m.Shown == 0, "the list of games stays until the game was read");
    Frames(4);
    Check(!m.IsRead && m.Shown == Id, "not if that takes long");
    const int backs = g_Backs;
    PressButton(HidNpadButton_B);
    Check(!m.IsRead && g_Backs == backs + 1, "b can leave the menu meanwhile");
    g_IsThreadStuck = false;
    Frames(1);
    Check(m.IsRead && m.Shown == Id && m.GameName == "First", "then the game is shown");

    g_IsThreadStuck = true;
    PressRow("B", "Details");
    Check(g_Page == Page_Mods && !m.HasDetails, "the mods stay until the details were read");
    Frames(4);
    Check(g_Page == Page_Details && !m.HasDetails, "not if that takes long");
    g_IsThreadStuck = false;
    PressMain("Back");
    Check(g_Page == Page_Mods && m.DetailsOf.empty(), "back closes them");

    g_IsThreadStuck = true;
    PressRow("B", "Details");
    PressMain("Sets");
    g_IsThreadStuck = false;
    PressMain("Back");
    Check(g_Page == Page_Mods, "details that were left before they were read don't open later");

    g_IsThreadStuck = true;
    PressMain("All games");
    Check(m.IsRead && m.Shown == Id, "the game stays until the list of games was read");
    ImGui::ActivateItemByID(ImHashStr("Sets", 0, GetWindow("Mods")->ID));
    Frames(1);
    g_IsThreadStuck = false;
    Frames(2);
    OpenGame(OtherId);
    Check(m.Shown == OtherId && g_Page == Page_Mods, "another game starts with its mods");
}

static void TestFocus(const Manager& m)
{
    static constexpr u64 id = 0x0100000000040000;
    const auto touch = [](float x, float y) { Frame({ .Touching = true, .TouchX = x, .TouchY = y }); Frames(4); };
    for (char name = 'a'; name < 'a' + 12; name++)
        Write("sdmc:/kaihen/contents/0100000000040000/mods/" + std::string(1, name) + "/romfs/" + name);
    g_Program = 0;
    Reopen();
    PressButton(HidNpadButton_Down);
    const ImGuiID game = ImGui::GetFocusID();
    const int backs = g_Backs;
    PressButton(HidNpadButton_B);
    Check(game != 0 && ImGui::GetFocusID() == game && g_Backs == backs + 1, "b in the list of games leaves the menu, and keeps the focus");
    OpenGame(id);
    PressButton(HidNpadButton_B);
    Check(m.Shown == 0 && g_Backs == backs + 1, "from a game, it only goes to that list");
    OpenGame(id);
    PressButton(HidNpadButton_Down);
    touch(10, 10);
    PressButton(HidNpadButton_Down);
    Check(HasFocus("c", "row"), "a touch next to the menu too");
    Frame({ .StickL = { 1000, -JOYSTICK_MAX } });
    Frames(4);
    Check(HasFocus("d", "row"), "the left stick moves it");
    for (int i = 0; i < 5; i++)
        PressButton(HidNpadButton_Down);
    PressButton(HidNpadButton_Right);
    const float scroll = GetList()->Scroll.y;
    PressButton(HidNpadButton_A);
    const bool was_open = g_Page == Page_Details;
    PressButton(HidNpadButton_B);
    Check(was_open && HasFocus("i", "Details") && scroll > 0 && GetList()->Scroll.y == scroll, "the list is where it was after the details");
    g_IsThreadStuck = true;
    Frame({ .Buttons = HidNpadButton_A });
    Frame({});
    Frame({ .Buttons = HidNpadButton_B });
    g_IsThreadStuck = false;
    Frames(4);
    Check(g_Page == Page_Mods && m.Shown == id && HasFocus("i", "Details"), "b while the details are read stays at the mods");

    // the row and the button that have the focus, if at least half of it can be seen
    const auto get_shown = [&]() -> std::string
    {
        const ImGuiWindow* list = GetList();
        const float y = ImGui::WindowRectRelToAbs(ImGui::GetCurrentContext()->NavWindow, list->NavRectRel[0]).GetCenter().y;
        for (const Mod& mod : m.Game.Mods)
            for (const char* label : { "row", "Details" })
                if (HasFocus(mod.Name.c_str(), label) && y >= list->InnerRect.Min.y && y <= list->InnerRect.Max.y)
                    return mod.Name + " " + label;
        return "";
    };
    PressButton(HidNpadButton_Left);
    for (const int direction : { 1, -1 })
    {
        for (int i = 0; i < 12 && direction < 0 && !HasFocus("a", "row"); i++)
            PressButton(HidNpadButton_Up);
        const ImGuiID top = ImGui::GetFocusID();
        bool is_slow = true;
        for (int i = 0; i < 40; i++)
        {
            const float before = GetList()->Scroll.y;
            Frame({ .StickR = { 0, direction * JOYSTICK_MAX / 2 } });
            is_slow &= (GetList()->Scroll.y - before) * direction <= 0;
        }
        const float end = direction > 0 ? 0 : GetList()->ScrollMax.y;
        Check(is_slow && ImGui::GetFocusID() == top && get_shown().empty() && GetList()->Scroll.y == end, direction > 0 ? "the right stick scrolls up without moving the highlight" : "and down");
        PressButton(direction > 0 ? HidNpadButton_Down : HidNpadButton_Up);
        Check(ImGui::GetFocusID() != top && get_shown().ends_with(" row") && fabsf(GetList()->Scroll.y - end) < 2 * Theme::RowHeight, "then the d-pad goes on at a row in view");
    }

    const ImVec2 pos(GetList()->Pos.x + 100, GetList()->Pos.y + 100);
    const ImGuiID old = ImGui::GetFocusID();
    for (int i = 0; i <= 30; i++)
        Frame({ .Touching = true, .TouchX = pos.x, .TouchY = pos.y + i * 10 });
    Frames(4);
    const float dragged = GetList()->Scroll.y;
    const int before = CountOn();
    PressButton(HidNpadButton_A);
    const std::string shown = get_shown();
    Check(CountOn() == before && ImGui::GetFocusID() != old && shown.ends_with(" row") && fabsf(GetList()->Scroll.y - dragged) < Theme::RowHeight / 2, "after it was dragged, a only shows the highlight, on a row in view");
    PressButton(HidNpadButton_A);
    Check(CountOn() == before + 1 && IsOn(shown.substr(0, 1)), "and the next one switches that mod");
}

// folders that can't be read. a link to itself is like a damaged one
static void TestUnreadable(const Manager& m)
{
    static constexpr u64 id = 0x0100000000050000, bad = 0x0100000000060000;
#define CONTENTS "sdmc:/kaihen/contents/"
    for (const char* name : { "a", "b" })
        Write(CONTENTS "0100000000050000/mods/" + std::string(name) + "/romfs/" + name);
    g_Program = id;
    Reopen();
    Switch("a");
    const char* const patches = "sdmc:/kaihen/nro_patches";
    Check(symlink("nro_patches", patches) == 0, "a folder is damaged");
    Reopen();
    Check(!m.CanRead, "then no game can be read");
    remove(patches);
    Close();
    g_Program = 0;
    Close();
    Check(Exists(CONTENTS "0100000000050000/romfs/a"), "what waited for the game to close isn't forgotten");

    g_Program = id;
    Reopen();
    Switch("b");
    mkdir(CONTENTS "0100000000060000", 0700);
    Check(symlink("mods", CONTENTS "0100000000060000/mods") == 0, "the folder of one game is damaged");
    Reopen();
    Close();
    g_Program = 0;
    Close();
    Check(Exists(CONTENTS "0100000000050000/romfs/b"), "that isn't a problem for the others");
    Reopen();
    Check(m.CanRead && std::count_if(m.Games.begin(), m.Games.end(), [](const GameEntry& game) { return !game.CanRead; }) == 1, "it's in the list");
    OpenGame(bad);
    Check(m.Shown == bad && !m.CanRead, "and can be opened");
    PressMain("All games");
    Check(m.Shown == 0 && m.CanRead, "and left again");
}

static void TestRivals(const Manager& m)
{
    static constexpr u64 id = 0x0100000000070000;
#define RIVALS CONTENTS "0100000000070000/"
    // K has a file that kaimods put there
    for (const char* file : { "A/romfs/x", "B/romfs/x", "B/romfs/y", "C/romfs/x", "C/romfs/y", "K/romfs/k", "K/romfs/z", "K/on.flag", "L/romfs/z", "M/romfs/k", "M/romfs/z" })
        Write(RIVALS "mods/" + std::string(file));
    Write("sdmc:/kaihen/mods/.state/0100000000070000/x.on", "kaihen/contents/0100000000070000/romfs/k\tx\n");
    g_Program = 0;
    Reopen();
    OpenGame(id);
    const auto get = [&](const char* name, const char* other)
    {
        const auto find = [&](const char* wanted) { return std::find_if(m.Game.Mods.begin(), m.Game.Mods.end(), [&](const Mod& mod) { return mod.Name == wanted; }) - m.Game.Mods.begin(); };
        const size_t index = find(name);
        return GetRivalText(m, index, GetRival(m, index, find(other))).Text;
    };
    Check(get("B", "C") == "If both are on, 2 files come from B" && get("C", "B") == "If both are on, 2 files come from B", "it says whose files are used if both are on");
    Switch("A");
    Check(get("A", "C") == "If both are on, 1 file comes from A" && get("C", "B") == "If both are on, 1 of 2 files comes from B", "also if a third mod has some of them");
    Switch("B");
    Switch("C");
    Check(GetText("C") == "All files come from other mods" && get("A", "B") == "1 file comes from A" && get("B", "A") == "1 file comes from A", "and if they are on");
    Check(get("B", "C") == "1 of 2 files comes from B" && get("C", "B") == "1 of 2 files comes from B", "without those of the third one");
    Write(RIVALS "mods/A/romfs/y");
    Reopen();
    OpenGame(id);
    Check(GetText("C") == "All files come from A" && get("B", "C") == "Neither mod's files are used" && get("C", "B") == "Neither mod's files are used", "or that all are from the third one");
    Switch("L");
    Check(get("K", "L") == "1 file comes from L" && get("L", "K") == "1 file comes from L", "a mod that kaimods is in the way of has no files there");
    Check(get("K", "M") == "If both are on, neither mod's files are used", "nor have two of them");

    // the details of files without a folder say where mods go
    Write(RIVALS "romfs/hand");
    Reopen();
    OpenGame(id);
    PressRow("Other files", "Details");
    const float height = GetWindow("Mods")->Size.y;
    Press(ImHashStr("Other files", 0, GetWindow("Mods")->ID), "row");
    Check(!m.Game.Mods[0].IsByHand && GetWindow("Mods")->Size.y == height, "the page stays as high when files copied by hand get a folder");
    PressMain("Back");

    for (int i = 0; i < 4; i++)
        Write(RIVALS "mods/x" + std::to_string(i) + "/romfs/x");
    std::string ini = "author=One\\nTwo\nsummary=";
    for (int i = 0; i < 100; i++)
        ini += "a\\n";
    Write(RIVALS "mods/A/mod.ini", ini);
    Reopen();
    OpenGame(id);
    PressRow("A", "Details");
    Check(GetFactsText(m, m.Game.Mods[0]).ends_with(", by One Two") && m.Details.Description.starts_with("a\na") && GetWindow("Mods")->ScrollMax.y == 0, "a description with many lines fits into the menu");
    Write(RIVALS "mods/A/mod.ini", ini + "\nauthor=" + std::string(1000, 'W'));
    Reopen();
    OpenGame(id);
    PressRow("A", "Details");
    Check(m.Details.Author.size() == 1000 && GetWindow("Mods")->ScrollMax.y == 0, "so does a very long author");
}

// on the keyboard, and closes it
static void Type(const char* text)
{
    static constexpr const char* rows[] = { "1234567890", "qwertyuiop", "asdfghjkl'", "zxcvbnm,.-_" };
    const auto tap = [](int x, int y) { Frame({ .Touching = true, .TouchX = 180.0f + x * 92, .TouchY = 394.0f + y * 68 }); Frames(4); };
    for (; *text != 0; text++)
    {
        if (*text == ' ')
            tap(4, 4);
        for (int y = 0; y < IM_COUNTOF(rows); y++)
            if (const char* key = strchr(rows[y], *text))
                tap(key - rows[y], y);
    }
    PressButton(HidNpadButton_Plus);
}

static void TestSearch(const Manager& m)
{
    static constexpr u64 id = 0x0100000000080000;
#define MANY CONTENTS "0100000000080000/mods/"
    const auto count_rows = [] { return (GetList()->ContentSize.y + 10) / Theme::RowHeight; };
    const auto in_search = [](const char* hint) { return ImHashStr(hint, 0, GetWindow("Mods")->ID); };
    const auto at_search = [&] { return ImGui::GetFocusID() == ImHashStr("##Search", 0, in_search("Search mods")); };
    for (int i = 0; i < 10; i++)
        Write(MANY + std::to_string(i) + "/romfs/" + std::to_string(i));
    g_Program = 0;
    Reopen();
    OpenGame(id);
    PressButton(HidNpadButton_Up);
    Check(!at_search(), "a short list has no search");
    static constexpr char special[] = "Track\u2122 Caf\u00c9\u2019s";
    Write(MANY + std::string(special) + "/romfs/a");
    Write(MANY "Track Two/romfs/b");
    Reopen();
    OpenGame(id);
    const float height = GetWindow("Mods")->Size.y;
    const bool at_first = HasFocus("0", "row");
    PressButton(HidNpadButton_Up);
    Check(at_first && at_search(), "in a long one, a controller starts below the search");
    PressButton(HidNpadButton_A);
    Type("track");
    Check(count_rows() == 2 && GetWindow("Mods")->Size.y == height, "it only shows what was searched for, and the menu stays as high");
    Press(in_search("Search mods"), "##Search");
    Type(" cafe's");
    PressButton(HidNpadButton_Down);
    PressButton(HidNpadButton_A);
    Check(count_rows() == 1 && IsOn(special) && CountOn() == 1, "what was found can be turned on, and plain small letters are enough to find it");
    PressButton(HidNpadButton_Right);
    PressButton(HidNpadButton_A);
    const bool was_open = g_Page == Page_Details;
    PressButton(HidNpadButton_B);
    Check(was_open && count_rows() == 1 && HasFocus(special, "Details"), "the search is still there after the details");
    Press(in_search("Search mods"), "##Search");
    Type("x");
    PressButton(HidNpadButton_Down);
    Check(GetWindow("Mods")->Size.y == height && ImGui::GetFocusID() == ImHashStr("Sets", 0, GetWindow("Mods")->ID), "if nothing is found, a controller goes on below the list");
    for (int i = 0; i < 4 && !at_search(); i++)
        PressButton(HidNpadButton_Up);
    PressButton(HidNpadButton_Right);
    for (int i = 0; i < 20; i++)
        Frame({ .Buttons = HidNpadButton_A });
    Frames(4);
    const bool was_cleared = count_rows() == 12 && at_search() && ImGui::GetActiveID() == 0;
    PressButton(HidNpadButton_Down);
    Check(was_cleared && HasFocus("0", "row"), "it can be cleared, and a controller goes on from there");

    Press(in_search("Search mods"), "##Search");
    Type("track");
    for (int i = 0; i < 6; i++)
        Write(CONTENTS "010000000009" + std::to_string(i) + "000/mods/a/romfs/a");
    g_Program = Id;
    Close();
    g_Program = 0;
    Reopen();
    Press(in_search("Search"), "##Search");
    Type("first");
    Check(m.Games.size() > Theme::SearchedRows && count_rows() == 1, "games can be searched too");
    PressButton(HidNpadButton_Down);
    PressButton(HidNpadButton_A);
    const bool was_shown = m.Shown == Id;
    PressMain("All games");
    Check(was_shown && count_rows() == 1, "the one that was found can be opened, and the search is still there after that");
    Press(in_search("Search"), "##clear");
    OpenGame(id);
    Check(count_rows() == 12, "the mods of a game that is opened again are all shown");
    Press(in_search("Search mods"), "##Search");
    Type("track");
    Reopen();
    const float top = GetWindow("Mods")->Pos.y;
    OpenGame(id);
    Check(count_rows() == 12, "also after the menu was closed");
    Check(GetWindow("Mods")->Pos.y == top, "the window stays where it is, also after the highest page");
}

int main()
{
    Log_SetName("test");
    char folder[] = "/tmp/mods_menu_test.XXXXXX";
    if (mkdtemp(folder) == nullptr || chdir(folder) != 0 || mkdir("sdmc:", 0700) != 0)
        return 1;
    Ui_Init();
    Reopen();
    const Manager& m = g_Manager;
    Check(m.IsRead && m.CanRead && m.Games.empty(), "it works without any mods");

    for (const char* file : { "/mods/A/romfs/a", "/mods/B/romfs/a", "/mods/C/romfs/c", "/mods/Empty/readme.txt" })
        Write(GAME + std::string(file));
    Write("sdmc:/kaihen/contents/0100000000010000/romfs/x");
    Reopen();
    Check(m.Shown == 0 && m.Games.size() == 2 && m.GameNames.size() == 2, "without a game, it lists those with mods");
    const void* first = (const void*)m.Games[0].Id;
    Check(ImGui::GetIO().NavVisible && ImGui::GetFocusID() == ImHashStr("row", 0, ImHashData(&first, sizeof(first), GetList()->ID)), "the first game is highlighted at first");
    OpenGame(Id);
    Check(m.Shown == Id && m.GameName == "First" && m.Game.Mods.size() == 4 && !IsOn("A") && GetText("A").empty(), "a game can be opened");
    Switch("A");
    Check(IsOn("A") && GetText("A").empty() && Exists(GAME "/romfs/a"), "a mod can be turned on");
    Switch("B");
    Check(GetText("B") == "All files come from A" && Exists(GAME "/mods/B/romfs/a") && GetStateText(m, 1).Color == Theme::BusyColor, "it says if another one wins");
    PressRow("B", "Details");
    Check(g_Page == Page_Details && m.HasDetails, "a mod has details");
    PressRow("A", "Swap");
    Check(m.Game.Mods[0].Name == "B" && GetText("A") == "All files come from B" && Exists(GAME "/mods/A/romfs/a") && g_Page == Page_Details, "there its files can be used instead");
    PressRow("A", "Swap");
    Check(m.Game.Mods[0].Name == "A" && IsOn("A") && GetText("A").empty(), "and swapped back");
    Press(ImHashStr("B", 0, GetWindow("Mods")->ID), "row");
    Check(!m.Game.Mods[1].IsWanted, "it can be turned off there too");
    Press(ImHashStr("B", 0, GetWindow("Mods")->ID), "row");
    PressButton(HidNpadButton_B);
    Check(g_Page == Page_Mods && HasFocus("B", "Details"), "b goes back to where it was");
    Switch("B");
    Switch("Empty");
    Check(!m.Game.Mods[3].IsWanted && GetText("Empty") == "No files kaiHEN can load", "one without files can't be switched");

    Switch("C");
    PressMain("Sets");
    PressMain("Save what's on now");
    Check(m.Game.Sets.size() == 1 && m.Game.Sets[0] == ModSet{ "A + 1 more", { "A", "C" } } && Exists(GAME "/mods/A + 1 more.set"), "what is on can be saved as a set");
    Check(HasFocus("A + 1 more", "row"), "it has the highlight then");
    PressMain("Save what's on now");
    Check(m.Game.Sets.size() == 1, "but not twice");
    PressMain("Back");
    PressMain("###all");
    Check(!IsOn("A") && GetText("A").empty() && !IsOn("C") && GetText("C").empty() && Exists(GAME "/mods/C/romfs/c"), "all can be turned off");
    PressMain("###all");
    Check(IsOn("A") && GetText("A").empty() && IsOn("C") && GetText("C").empty() && !m.Game.Mods[1].IsWanted && !Exists(GAME "/mods/all-off.txt"), "and the same ones back on");
    Switch("A");
    Switch("B");
    PressMain("Sets");
    PressRow("A + 1 more", "row");
    Check(m.Game.Mods[0].IsWanted && !m.Game.Mods[1].IsWanted && Exists(GAME "/mods/B/romfs/a") && Exists(GAME "/romfs/a"), "a set turns on its mods and turns off the others");
    PressMain("Back");
    Switch("C");
    Switch("B");
    PressMain("Sets");
    PressMain("Save what's on now");
    Check(m.Game.Sets.size() == 2 && HasName(m.Game.Sets[1].Mods, "B") && Exists(GAME "/mods/A + 1 more (2).set"), "two sets don't get the same name");
    PressRow("A + 1 more (2)", "###Delete");
    PressRow("A + 1 more (2)", "###Delete");
    PressMain("Back");
    Switch("B");
    PressMain("All games");
    Check(m.Shown == 0 && m.Games.size() == 2, "it goes back to the list");

    g_Program = Id + 1;
    Reopen();
    Check(m.Shown == Id && m.Running == Id, "the mods of the running game are shown first");
    Switch("A");
    Switch("C");
    Check(GetText("A") == "Turns off when you close the game" && GetText("C") == "Turns on when you close the game", "changes wait while it runs");
    Switch("B");
    Check(GetText("B") == "Turns on when you close the game" && Exists(GAME "/romfs/a") && Exists(GAME "/mods/B/romfs/a"), "one can take the place of another");
    Close();
    Check(Exists(GAME "/mods/C/romfs/c"), "also after the menu is closed");
    g_Program = 0;
    Close();
    Check(Exists(GAME "/romfs/c") && Exists(GAME "/mods/A/romfs/a") && Exists(GAME "/romfs/a"), "they are made once the game is closed");

    g_Program = Id;
    Reopen();
    Switch("A");
    Close();
    g_Program = 0;
    g_StartsAtSave = Id;
    Close();
    Check(g_Program == Id && Exists(GAME "/mods/A/romfs/a"), "nothing more moves once the game is started again");
    g_Program = 0;
    Close();
    Check(!Exists(GAME "/mods/A/romfs/a") && Exists(GAME "/romfs/a") && Exists(GAME "/mods/B/romfs/a"), "the rest does when it's closed, without opening the menu");

    static constexpr u64 third = 0x0100000000030000;
    for (const char* name : { "P", "Q", "R", "S" })
        Write("sdmc:/kaihen/contents/0100000000030000/mods/" + std::string(name) + "/romfs/z");
    Reopen();
    OpenGame(third);
    for (const char* name : { "P", "Q", "R", "S" })
        Switch(name);
    PressRow("S", "Details");
    PressButton(HidNpadButton_Down);
    const bool was_at_swap = HasFocus("P", "Swap");
    PressButton(HidNpadButton_A);
    Check(was_at_swap && m.Game.Order == std::vector<std::string>{ "S", "P", "Q", "R" }, "swapping with a controller only moves the mod that is shown");
    PressButton(HidNpadButton_B);
    const bool was_at_details = HasFocus("S", "Details");
    PressButton(HidNpadButton_Up);
    Check(was_at_details && HasFocus("R", "Details"), "up and down stay at the buttons");
    PressMain("Sets");
    PressMain("Save what's on now");
    PressMain("Back");
    Check(ImGui::GetFocusID() == ImHashStr("Sets", 0, GetWindow("Mods")->ID), "it goes back to the sets' button");
    Switch("Q");
    PressMain("Sets");
    PressMain("Save what's on now");
    PressRow("P + 2 more", "###Delete");
    PressRow("P + 2 more", "###Delete");
    Check(m.Game.Sets.size() == 1 && HasFocus("P + 3 more", "###Delete"), "after a set was deleted, it goes on with the next one");
    PressRow("P + 3 more", "###Delete");
    PressRow("P + 3 more", "###Delete");
    Check(m.Game.Sets.empty() && ImGui::GetFocusID() == ImHashStr("Save what's on now", 0, GetWindow("Mods")->ID), "or with the only button that is left");
    PressMain("Back");
    PressRow("Q", "Details");
    if (system("rm -r sdmc:/kaihen/contents/0100000000030000/mods/Q") != 0)
        return 1;
    Manager_Lock();
    g_NeedsRead = true;
    Manager_Unlock();
    Frames(4);
    Check(g_Page == Page_Mods && ImGui::GetFocusID() != 0, "the details of a mod that is gone close");
    if (system("rm -r sdmc:/kaihen/contents/0100000000030000") != 0)
        return 1;

    static constexpr char error[] = "Can't move files. See /logs/nx2-imgui-mods.log";
    g_Program = Id;
    Reopen();
    Switch("A");
    Close();
    mkdir(GAME "/mods/A/romfs", 0700);
    mkdir(GAME "/mods/A/romfs/a", 0700); // a folder where its file should go
    g_Program = 0;
    Close();
    Close();
    g_Program = Id + 1;
    g_ReopensAtName = true;
    OpenMenu();
    Frame({});
    Check(!m.IsRead, "what was read before the menu was opened again isn't shown");
    g_Program = 0;
    Frames(4);
    OpenGame(Id);
    Check(GetText("A") == error && GetText("B") == error, "what failed while the menu was closed is shown when it's opened");
    rmdir(GAME "/mods/A/romfs/a");
    Reopen();
    OpenGame(Id);
    Check(!IsOn("A") && GetText("A").empty() && Exists(GAME "/mods/A/romfs/a"), "until it worked");
    Check(!IsOn("B") && GetText("B").empty(), "an error that was seen is gone the next time");
    Switch("B");
    Check(IsOn("B") && GetText("B").empty() && Exists(GAME "/romfs/a"), "and it can be turned on again");
    Close();
    g_Program = OtherId;
    Reopen();
    PressMain("All games");
    OpenGame(Id);
    Switch("C");
    Check(!IsOn("C") && GetText("C").empty() && Exists(GAME "/mods/C/romfs/c"), "another game doesn't matter");
    g_IsPmBroken = true;
    Switch("C");
    Check(GetText("C") == "Turns on when you close the game" && Exists(GAME "/mods/C/romfs/c"), "nothing moves while it's not known what runs");
    g_IsPmBroken = false;
    Frames(4);
    Check(IsOn("C") && GetText("C").empty(), "it's done when that is known again");

    g_IsThreadStuck = true;
    Switch("B");
    Switch("C");
    Switch("C");
    Check(GetText("B") == "Turning off..." && IsOn("C") && GetText("C").empty(), "the menu works while the files are moving");
    g_IsThreadStuck = false;
    Frames(4);
    Check(!IsOn("B") && GetText("B").empty() && IsOn("C") && GetText("C").empty() && Exists(GAME "/mods/B/romfs/a"), "then the last choice counts");

    Write(GAME "/romfs/hand");
    Reopen();
    PressMain("All games");
    OpenGame(Id);
    Switch("Other files");
    Check(!IsOn("Other files") && GetText("Other files").empty() && Exists(GAME "/mods/Other files/romfs/hand") && Exists(GAME "/romfs/c"), "files that were copied by hand can be turned off");

    Write(GAME "/mods/C/romfs/c", "new");
    PressMain("All games");
    OpenGame(Id);
    Check(IsOn("C") && GetText("C").empty() && !Exists(GAME "/mods/C/romfs/c"), "a new version of a mod that was copied while the menu is open is used once its game is opened again");

    g_Program = Id;
    Reopen();
    const bool was_wanted = m.Game.Mods[0].IsWanted;
    PressButton(HidNpadButton_A);
    Check(m.Shown == Id && m.Game.Mods[0].IsWanted != was_wanted, "a controller starts at the first mod");
    PressButton(HidNpadButton_Up);
    PressButton(HidNpadButton_A);
    Check(m.Shown == 0, "and gets to the other games");
    OpenGame(OtherId);
    Open();
    Check(m.Shown == Id, "the running game is shown again, however soon the menu is reopened");
    PressMain("All games");
    const auto has_focus = [](u64 id)
    {
        const void* pointer = (const void*)id;
        return ImGui::GetFocusID() == ImHashStr("row", 0, ImHashData(&pointer, sizeof(pointer), GetList()->ID));
    };
    Check(has_focus(OtherId), "the list goes on at the game that was opened last");
    const u64 button = m.Games[0].Id == OtherId ? HidNpadButton_Down : HidNpadButton_Up;
    PressButton(button);
    const bool has_moved = has_focus(Id);
    g_Program = 0;
    Reopen();
    Check(m.Shown == 0 && has_moved && has_focus(Id), "or that was only highlighted when the menu was closed");
    g_Program = 0;
    Reopen();
    g_Program = Id;

    for (int i = 0; i < 12; i++)
        Write(GAME "/mods/many" + std::to_string(i) + "/romfs/" + std::to_string(i));
    Reopen();
    const ImVec2 name(GetList()->Pos.x + 50, GetList()->Pos.y + 200);
    const int on = CountOn();
    for (int i = 0; i <= 10; i++)
        Frame({ .Touching = true, .TouchX = name.x, .TouchY = name.y - i * 10 });
    Frame({});
    Check(GetList()->Scroll.y >= 80, "the list can be dragged");
    Frames(4);
    Check(CountOn() == on, "without switching the mod under the finger");
    ImGui::SetScrollY(GetList(), 0);
    Frames(2);
    for (int i = 0; i <= 10; i++)
        Frame({ .Touching = true, .TouchX = GetList()->Pos.x + Width - ButtonWidth / 2, .TouchY = GetList()->Pos.y + 3 * Theme::RowHeight + 45 - i * 3 });
    Frames(4);
    Check(g_Page == Page_Mods && GetList()->Scroll.y >= 15, "a swipe that starts on details only drags it too");
    Frame({ .Touching = true, .TouchX = name.x, .TouchY = name.y + Theme::RowHeight });
    Frame({ .Touching = true, .TouchX = name.x, .TouchY = name.y + Theme::RowHeight });
    Frames(4);
    Check(CountOn() != on, "a tap on its name does");

    PressMain("Sets");
    const ImGuiWindow* list = GetList();
    const auto tap = [&]
    {
        const InputState touch = { .Touching = true, .TouchX = list->Pos.x + Width - ButtonWidth / 2, .TouchY = list->Pos.y + Theme::RowHeight / 2 };
        Frame(touch);
        Frame(touch);
        Frames(4);
    };
    tap();
    Check(m.Game.Sets.size() == 1, "deleting one takes two presses");
    PressButton(HidNpadButton_Down); // only shows the highlight again
    PressButton(HidNpadButton_Down);
    tap();
    Check(m.Game.Sets.size() == 1, "in a row");
    tap();
    Check(m.Game.Sets.empty() && !Exists(GAME "/mods/A + 1 more.set"), "then it's gone");
    PressMain("Back");
    const int before = CountOn();
    const InputState on_switch = { .Touching = true, .TouchX = GetList()->Pos.x + Width - ButtonWidth - Theme::Gap - Theme::SwitchSize.x / 2, .TouchY = name.y + Theme::RowHeight };
    Frame(on_switch);
    Frame(on_switch);
    Frames(4);
    Check(CountOn() != before, "a tap on its switch turns a mod on or off too");

    const auto open = [&](u64 id)
    {
        g_Program = id;
        Reopen();
    };
    for (int i = 0; i < 12; i++)
        Write("sdmc:/kaihen/contents/0100000000010000/mods/mod" + std::to_string(i) + "/romfs/" + std::to_string(i));
    open(Id);
    for (int i = 0; i < 12; i++)
    {
        Frame({ .Buttons = HidNpadButton_Down });
        Frames(2);
    }
    const bool was_scrolled = GetList()->Scroll.y > 0;
    open(OtherId);
    Check(was_scrolled && GetList()->Scroll.y == 0, "the list of the next game starts at the top");

    PressMain("All games");
    const auto find_game = [&] { return *std::find_if(m.Games.begin(), m.Games.end(), [](const GameEntry& game) { return game.Id == OtherId; }); };
    Check(find_game().OnCount == 0 && find_game().HasByHand, "the list of games also counts other files if all mods are off");
    open(OtherId);
    Switch("Other files");
    Switch("mod3");
    PressMain("###all");
    if (system("rm -r sdmc:/kaihen/contents/0100000000010000/mods/mod3") != 0)
        return 1;
    open(OtherId);
    g_Program = 0;
    PressMain("###all");
    Check(m.Game.AllOff.empty() && !Exists("sdmc:/kaihen/contents/0100000000010000/mods/all-off.txt"), "mods that are gone can't be turned back on, but it isn't offered forever");
    Write("sdmc:/kaihen/mods/.state/0100000000010000/x.on", "kaihen/contents/0100000000010000/romfs/4\tx\n");
    open(OtherId);
    Switch("mod4");
    Check(GetText("mod4") == "Conflicts with a mod in KaiMods" && !IsOn("mod4"), "a mod blocked by KaiMods can't be turned on");

    Write(GAME "/mods/Code/exefs/00ff.ips");
    Write(GAME "/mods/Code/romfs/code");
    Write(GAME "/mods/Alternative/romfs/code");
    g_Program = 0;
    Reopen();
    OpenGame(Id);
    Switch("Code");
    g_PatchUse = PatchUse_NotUsed;
    Reopen();
    OpenGame(Id);
    Check(IsOn("Code") && GetText("Code").empty(), "a patch can't be checked while the game doesn't run");
    g_Program = Id;
    Reopen();
    Check(GetText("Code") == "kaiHEN didn't apply this patch", "it says if a patch isn't used");
    g_PatchUse = PatchUse_Replaced;
    Reopen();
    Check(GetText("Code") == "Another mod patches the same code", "or if another one replaced it");
    g_PatchUse = PatchUse_OtherVersion;
    Reopen();
    Check(GetText("Code") == "Patch is for a different game version" && GetText("B") != GetText("Code"), "or why");
    g_IsThreadStuck = true;
    Switch("B");
    Check(GetText("Code") == "Patch is for a different game version", "also right after another mod was switched");
    Switch("B");
    g_IsThreadStuck = false;
    Frames(4);
    PressRow("Code", "Details");
    g_IsThreadStuck = true;
    const auto code_index = [&] { return std::ranges::find(m.Game.Mods, "Code", &Mod::Name) - m.Game.Mods.begin(); };
    const auto old_index = code_index();
    PressRow("Alternative", "Swap");
    Check(code_index() != old_index && GetText("Code") == "Patch is for a different game version" && GetText("Alternative").empty(),
        "the patch result stays with the mod when priorities change before the next read");
    PressRow("Alternative", "Swap");
    Check(code_index() == old_index, "the same rival can be swapped back without waiting for the sd card");
    g_IsThreadStuck = false;
    g_PatchUse = PatchUse_Used;
    Reopen();
    Check(GetText("Code") == "Patch applied", "or that it's used");
    g_PatchUse = PatchUse_Unknown;
    Reopen();
    Check(GetText("Code") == "Can't verify the patch, see /logs", "or that it can't tell");
    g_PatchUse = PatchUse_Used;
    // the menu asked once to know which game to show, and then again
    g_PmFailures = 3;
    g_NeedsRead = true;
    Frames(2);
    Check(m.Running == Id && GetText("Code") == "Patch applied", "it asks again if it can't find out what runs");
    PressMain("###all");
    Check(GetText("Code") == "Turns off when you close the game", "it can be turned off");
    g_Program = 0;
    Reopen();
    Check(!m.HasTooManyPatches, "a few patches are fine");
    for (int i = 0; i < 65; i++)
        Write("sdmc:/kaihen/exefs_patches/a/" + std::to_string(10 + i) + ".ips");
    Reopen();
    Check(m.HasTooManyPatches, "it says if there are too many for kaihen");
    StartGame(Id + 1, 3, 205);
    Reopen();
    Check(m.Started.Id == Id && GetLoadedText(m.Started) == "kaiHEN loaded 3 romfs files at the last start of the game", "it says what kaihen loaded");
    StartGame(Id + 1, 0, 200);
    Reopen();
    Check(GetLoadedText(m.Started) == "kaiHEN loaded romfs.bin at the last start of the game", "also without single files");
    StartGame(Id + 1, 0, 0);
    Reopen();
    OpenGame(Id);
    Check(GetLoadedText(m.Started) == "kaiHEN loaded no romfs files at the last start of the game" && GetGameText(m).Text.ends_with(" on"), "or that there was nothing, whatever it loaded before");
    StartGame(Id + 1, 3, 205, 0x123);
    Reopen();
    OpenGame(Id);
    Check(GetGameText(m).Text.ends_with(" on, but romfs files didn't load: 0x123"), "and if it couldn't");
    g_Phase = HenLayeredFsPhase_Disabled;
    Reopen();
    OpenGame(Id);
    Manager with_mod = m;
    with_mod.Game.Mods[0].IsWanted = true;
    Check(m.IsOff && GetGameText(with_mod).Color == Theme::DimColor && m.Game.Mods.size() > Theme::SearchedRows && GetWindow("Mods")->ScrollMax.y == 0,
        "it says when kaihen doesn't load mods, and that fits with a long list");
    g_Phase = HenLayeredFsPhase_Ready;
    TestPages(m);
    TestFocus(m);
    TestUnreadable(m);
    TestRivals(m);
    TestSearch(m);
    Check(!g_HasFlashed, "the menu always has the size of what is in it");
    ImGui::DestroyContext();
    if (chdir("/") != 0 || system((std::string("rm -r ") + folder).c_str()) != 0)
        return 1;
    return CheckResult();
}
