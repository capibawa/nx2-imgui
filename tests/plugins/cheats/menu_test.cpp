// presses the buttons of the cheat menu, with the real helper and a fake game

#include "../../check.h"
#define main RunPlugin
#include "../../../plugins/cheats/main.cpp"
#undef main
#include "helper/keys.h"
#include "helper/search.h"
#include "imgui_internal.h"
#include "nx2-imgui/game.h"
#include "ui.h"
#include <kaihen.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#define CODES "/kaihen/contents/0400000000001000/cheats/0102030405060708.txt"

alignas(0x1000) static u8 g_Heap[0x10000];
static CheatLink     g_Link;
static OverlayStatus g_Status;
static u64           g_Ns = 1000000000;
static bool          g_HelperPaused;
static int           g_PadResizes;

const HelperFile CheatHelper = {};
static InstallState g_Install;
InstallState Install_GetState(u64, const HelperFile&) { return g_Install; }
bool Install_Add(u64, const HelperFile&) { g_Install = Install_Added; return true; }
static int g_Removals;
int Install_RemoveAll(const HelperFile&) { return ++g_Removals; }
static int g_MadeMods;
void Install_MakeMod(u64, const HelperFile&) { g_MadeMods++; }
void Overlay_Log(const char*, ...) {}
const OverlayStatus& Overlay_GetStatus() { return g_Status; }
Result Overlay_Run(const OverlayInfo&) { return 0; }
static int g_Backs;
void Overlay_GoBack() { g_Backs++; }
u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
Result svcGetInfo(u64* out, u32, Handle, u64) { *out = 0x0400000000001000; return 0; }

Result svcQueryMemory(MemoryInfo* out, u32*, u64 address)
{
    const u64 heap = (u64)g_Heap;
    if (address >= heap + sizeof(g_Heap))
        return 1;
    *out = address < heap ? MemoryInfo{ address, heap - address, 0, 0, 0 } : MemoryInfo{ heap, sizeof(g_Heap), MemType_Heap, 0, Perm_Rw };
    return 0;
}

bool Overlay_OpenSdCard() { return true; }
static bool g_CanSave = true;
bool Overlay_ReplaceFile(const char* path, const char*, const void* data, size_t size)
{
    FILE* f = g_CanSave ? fopen(path, "wb") : nullptr;
    return f != nullptr && fwrite(data, 1, size, f) == size && fclose(f) == 0;
}
u64 Keys_Read() { return 0; }
Result kaihenWriteCode(Service*, const KaihenCodeWrite*, size_t, const void*, size_t, u32*) { return 0; }
std::vector<GameModule> Game::FindModules() { return { {}, { (u64)g_Heap, (u64)g_Heap + sizeof(g_Heap) } }; }
std::vector<u8> Game::ReadBuildId(const GameModule&) { return { 1, 2, 3, 4, 5, 6, 7, 8 }; }

Result Game::Open(u64 pid) { return pid == g_Status.GamePid ? 0 : 1; }
void Game::Close() {}
void Game::Disconnect() {}
static bool g_HasHelper = true;
u64 Game::Find(u64) { return g_HasHelper ? (u64)&g_Link : 0; }
bool Game::Read(u64 address, void* out, size_t size) { memcpy(out, (const void*)address, size); return true; }
bool Game::Write(u64 address, const void* data, size_t size) { memcpy((void*)address, data, size); return true; }

static bool IsPadOpen() { return ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup); }

static void Frames(int count, const InputState& in = {})
{
    static ImVec2 pad_size;
    while (count-- > 0)
    {
        g_Ns += 50000000;
        Ui_Draw(in, g_Status, DrawMenu);
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
            texture->SetStatus(ImTextureStatus_OK);
        if (!g_HelperPaused)
            Search_Update(&g_Link);
        const ImVec2 size = IsPadOpen() ? ImGui::GetCurrentContext()->OpenPopupStack[0].Window->Size : ImVec2();
        g_PadResizes += size.x != 0 && pad_size.x != 0 && (size.x != pad_size.x || size.y != pad_size.y);
        pad_size = size;
    }
}

static void StartGame(u64 pid)
{
    memset(g_Heap, 0, sizeof(g_Heap));
    g_Link = { .Magic = CheatMagic, .Version = CheatVersion };
    Search_Update(&g_Link);
    g_Status.GamePid = pid;
}

static void Press(ImGuiID id)
{
    ImGui::ActivateItemByID(id);
    Frames(10);
}

static ImGuiID GetMenuId() { return ImGui::GetIDWithSeed((int)g_Status.GamePid, ImGui::FindWindowByName("Cheats")->ID); }
static ImGuiID InMenu(const char* label) { return ImHashStr(label, 0, GetMenuId()); }

static void PressPad(const char* label)
{
    if (IsPadOpen())
        Press(ImHashStr(label, 0, ImGui::GetCurrentContext()->OpenPopupStack[0].Window->ID));
}

static void Type(const char* number)
{
    for (; *number != 0; number++)
    {
        const char key[] = { *number, 0 };
        PressPad(key);
    }
}

static ImGuiWindow* GetList(const char* name)
{
    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
        if (strstr(window->Name, name) != nullptr && window->Active)
            return window;
    return nullptr;
}

static void PressButton(u64 button)
{
    Frames(1, { .Buttons = button });
    Frames(5);
}
static bool HasFocus(const char* list, const char* label, int row = -1)
{
    const ImGuiWindow* window = GetList(list);
    return window != nullptr && ImGui::GetCurrentContext()->NavId == ImHashStr(label, 0, row < 0 ? window->ID : ImGui::GetIDWithSeed(row, window->ID));
}

static void PressMatch(int index)
{
    char label[16];
    snprintf(label, sizeof(label), "###%d", index);
    if (const ImGuiWindow* list = GetList("/matches_"))
        Press(ImHashStr(label, 0, list->ID));
}
static void PressFirstMatch() { PressMatch(0); }

static void PressCheat(const char* label)
{
    if (const ImGuiWindow* list = GetList("/cheats_"))
        Press(ImHashStr(label, 0, ImGui::GetIDWithSeed(0, list->ID)));
}

template<typename T> static T& At(size_t offset) { return *(T*)(g_Heap + offset); }

static void OpenTab(const char* label) { Press(InMenu(label)); }

static void Find(int type, const char* number)
{
    OpenTab("Memory search");
    Press(InMenu("New search"));
    g_Menu.Type = type;
    Press(InMenu("Enter value"));
    Type(number);
    PressPad("Search");
}

// of the ones around another one
static ImGuiID InMemory(int index) { return ImHashStr("##value", 0, ImGui::GetIDWithSeed(index, GetMenuId())); }

static void ChooseType(int index)
{
    Press(InMenu("Type"));
    Press(ImHashStr("choice", 0, ImGui::GetIDWithSeed(index, ImGui::GetCurrentContext()->OpenPopupStack[0].Window->ID)));
}

static void PressCode(int index)
{
    if (!g_Menu.ShowsCodes)
        OpenTab("Cheat codes");
    if (const ImGuiWindow* list = GetList("/codes_"))
        Press(ImHashStr("##code", 0, ImGui::GetIDWithSeed(index, list->ID)));
}

static void WriteCodes(const char* text)
{
    if (FILE* f = fopen("sdmc:" CODES, "wb"))
    {
        fputs(text, f);
        fclose(f);
    }
}

int main()
{
    char folder[] = "/tmp/menu_test.XXXXXX";
    if (mkdtemp(folder) == nullptr || chdir(folder) != 0)
        return 1;
    for (const char* path : { "sdmc:", "sdmc:/kaihen", "sdmc:/kaihen/contents", "sdmc:/kaihen/contents/0400000000001000", "sdmc:/kaihen/contents/0400000000001000/cheats" })
        mkdir(path, 0700);
    Ui_Init();
    g_Status.Height = 720;
    Check(strcmp(Describe(), "No game") == 0 && g_OnCount == 0, "the plugin list says when no game is running");
    StartGame(5);
    Frames(5);

    Press(InMenu("Enter value"));
    Type("120");
    for (int i = 0; i < 3; i++)
        PressPad("Delete");
    Check(IsPadOpen() && g_PadResizes == 0, "the pad doesn't flicker when it opens or while typing");
    Type("120");
    g_HelperPaused = true;
    PressPad("Search");
    const ImGuiWindow* menu = ImGui::FindWindowByName("Cheats");
    Check(Cheats_IsSearching() && menu->ContentSize.y >= 3 * Theme::ControlHeight + Theme::SmallTextSize, "the tabs, progress bar, hint and new search button each have their own line");
    const ImVec2 tab(menu->WorkRect.Max.x - 100, menu->WorkRect.Min.y + 16);
    for (int i = 0; i < 6; i++)
        Frames(1, { .Touching = true, .TouchX = tab.x + i * 10, .TouchY = tab.y });
    Frames(5);
    Check(!g_Menu.ShowsCodes, "a drag over the other tab keeps the search in view");
    Frames(2, { .Touching = true, .TouchX = tab.x, .TouchY = tab.y });
    Frames(5);
    Check(g_Menu.ShowsCodes, "a tap opens the other tab while the search is running");
    g_HelperPaused = false;
    Frames(5);

    OpenTab("Memory search");
    Press(InMenu("New search"));
    Check(ImGui::GetCurrentContext()->NavId == InMenu("Enter value"), "a new search starts at the button that opens the pad");
    At<u32>(0x100) = At<u32>(0x200) = 5;
    Find(0, "5");
    At<u32>(0x100) = 6;
    Press(InMenu("Increased"));
    PressFirstMatch();
    Type("9");
    PressPad("Change");
    Check(!IsPadOpen() && At<u32>(0x100) == 9 && At<u32>(0x200) == 5, "it finds a number and changes it");

    g_HelperPaused = true;
    Find(0, "5");
    Find(0, "9");
    g_HelperPaused = false;
    Frames(10);
    Check(!Cheats_IsSearching() && g_Link.Status.MatchCount == 1 && g_Link.Status.Shown[0].Address == (u64)&At<u32>(0x100), "a search that doesn't end can be started over");

    g_HelperPaused = true;
    PressCheat("Change");
    Type("12");
    PressPad("Change");
    PressCheat("##freeze");
    g_HelperPaused = false;
    Frames(10);
    At<u32>(0x100) = 1;
    Frames(10);
    Check(At<u32>(0x100) == 12, "freezing keeps the new number, also when the helper was slow");
    PressCheat("Remove");
    At<u32>(0x100) = 1;
    Frames(10);
    Check(At<u32>(0x100) == 1 && g_Link.Command.Edits[0].Address == 0, "a removed cheat does nothing");
    g_HelperPaused = true;
    PressFirstMatch();
    Type("34");
    PressPad("Change");
    PressFirstMatch();
    PressPad("Freeze");
    PressPad("Change");
    g_HelperPaused = false;
    Frames(10);
    Check(At<u32>(0x100) == 34 && g_Link.Command.Edits[0].Frozen, "a new number can be frozen in the list before the helper wrote it");
    PressCheat("Remove");

    At<float>(0x300) = 100000.0625f;
    Find(1, "100000");
    PressFirstMatch();
    PressPad("Freeze");
    PressPad("Change");
    Check(g_Link.Command.Edits[0].Frozen && At<float>(0x300) == 100000.0625f, "only freezing a number doesn't round it");

    for (int i = 0; i < 9; i++)
        At<u32>(0x400 + i * 0x40) = 1234;
    Find(0, "1234");
    const ImGuiWindow* list = GetList("/matches_");
    const float x = list->Pos.x + 50, y = list->Pos.y + 150;
    for (int i = 0; i <= 10; i++)
        Frames(1, { .Touching = true, .TouchX = x, .TouchY = y - i * 10 });
    Frames(5);
    Check(list->Scroll.y >= 80 && !IsPadOpen(), "the list can be dragged without choosing one");
    Frames(1, { .Buttons = HidNpadButton_Down });
    Frames(2);
    Frames(1, { .Buttons = HidNpadButton_A });
    Frames(5);
    Check(IsPadOpen(), "after that, a controller can still choose one");
    Frames(1, { .Buttons = HidNpadButton_B });
    Frames(5);
    const int backs = g_Backs;
    PressButton(HidNpadButton_B);
    Check(backs == 0 && g_Backs == 1 && !IsPadOpen(), "b closes the pad first, and then leaves the menu");
    Frames(2, { .Touching = true, .TouchX = x, .TouchY = y });
    Frames(5);
    Check(IsPadOpen(), "and so can a tap");
    PressPad("Change");

    At<u32>(0x10C4) = 1500;
    At<u32>(0x10D8) = 77;
    At<float>(0x10DC) = 0.5f;
    Find(0, "1500");
    PressFirstMatch();
    PressPad("View memory");
    const auto is_at = [](ImGuiID id) { return ImGui::GetCurrentContext()->NavId == id; };
    // it's in the fifth of eight lines
    Check(!IsPadOpen() && g_Menu.Page == (u64)&At<u32>(0x1080) && is_at(InMemory(17)), "the memory around a number can be shown");
    PressButton(HidNpadButton_Down); // only shows the highlight again
    PressButton(HidNpadButton_Down);
    PressButton(HidNpadButton_Right);
    PressButton(HidNpadButton_A);
    Type("78");
    PressPad("Change");
    Check(At<u32>(0x10D8) == 78 && At<u32>(0x10C4) == 1500 && is_at(InMemory(22)), "and changed");
    PressButton(HidNpadButton_A);
    const bool was_shown = IsPadOpen();
    PressButton(HidNpadButton_B);
    Check(was_shown && !IsPadOpen() && g_Menu.Viewed != 0, "b closes the pad first");
    Press(InMemory(23));
    PressPad("View memory");
    Check(g_Menu.Page == (u64)&At<u32>(0x1090) && is_at(InMemory(19)), "one of them can become the middle");
    g_HelperPaused = true;
    Press(InMenu("Down"));
    Press(InMemory(0));
    Check(IsPadOpen(), "the numbers after them are there at once");
    PressButton(HidNpadButton_B);
    Press(InMenu("Up"));
    g_HelperPaused = false;
    Press(InMenu("Down"));
    Check(g_Menu.Page == (u64)&At<u32>(0x1110) && Cheats_Update(5).View.Address == g_Link.Command.ViewAddress && g_Link.Command.ViewAddress == (u64)&At<u32>(0x1090), "it can go further");
    ChooseType(3);
    const bool is_middle = g_Menu.Page == (u64)&At<u32>(0x1130);
    ChooseType(1);
    Check(is_middle && g_Menu.Page == (u64)&At<u32>(0x1110) && g_Menu.ViewType == 1, "and stays there with another type");
    Press(InMenu("Up"));
    Press(InMemory(18));
    Type("2.5");
    PressPad("Freeze");
    PressPad("Change");
    At<float>(0x10D8) = 0;
    Frames(5);
    Check(At<float>(0x10D8) == 2.5f, "one that was changed already can get another type");
    PressButton(HidNpadButton_B);
    Check(g_Backs == 1, "b in the memory only leaves that");
    Check(g_Menu.Viewed == 0 && g_Link.Command.ViewAddress == 0 && GetList("/matches_") != nullptr, "then b goes back");
    At<u32>(0x1200) = 1500;
    Find(0, "1500");
    PressMatch(1);
    PressPad("View memory");
    Press(InMemory(18));
    PressPad("View memory");
    PressButton(HidNpadButton_B);
    Check(HasFocus("/matches_", "###1"), "to the number that it came from");
    PressCheat("Change");
    PressPad("View memory");
    Check(is_at(InMemory(16)) && Types[g_Menu.ViewType].Type == CheatType_Float, "a changed number can be shown too, with its type");
    PressButton(HidNpadButton_B);
    PressCheat("Remove");

    // everything from the number to the search without moving the highlight
    At<u32>(0x1400) = At<u32>(0x1500) = 700;
    PressButton(HidNpadButton_Y);
    const bool was_started_over = !g_Menu.HasMatches;
    PressButton(HidNpadButton_Down);
    const ImGuiID last_focus = ImGui::GetCurrentContext()->NavId;
    PressButton(HidNpadButton_Y);
    Frames(20, { .Buttons = HidNpadButton_Y });
    const bool shows_windows = ImGui::GetCurrentContext()->NavWindowingTarget != nullptr;
    Frames(5);
    Check(last_focus != 0 && is_at(last_focus) && !shows_windows, "y does nothing where nothing can be started over");
    g_Menu.Type = 0;
    PressButton(HidNpadButton_X);
    Type("7009");
    PressButton(HidNpadButton_Y);
    Check(was_started_over && g_Menu.HasMatches == false && strcmp(g_Pad.Text, "700") == 0, "y starts over, and deletes a digit while the pad is open");
    PressButton(HidNpadButton_X);
    PressButton(HidNpadButton_L);
    Check(IsPadOpen() && strcmp(g_Pad.Text, "700") == 0 && !g_Menu.HasMatches, "the buttons of the menu do nothing while the pad is open");
    Frames(20, { .Buttons = HidNpadButton_Y });
    PressButton(HidNpadButton_Plus);
    Check(IsPadOpen() && g_Pad.Text[0] == 0, "holding y deletes all, and an empty number can't be searched for");
    Type("700");
    PressButton(HidNpadButton_Plus);
    const u32 found = g_Link.Status.MatchCount;
    At<u32>(0x1400) = 701;
    At<u32>(0x1500) = 699;
    PressButton(HidNpadButton_L);
    Check(!IsPadOpen() && found == 2 && g_Link.Status.MatchCount == 1 && g_Link.Status.Shown[0].Address == (u64)&At<u32>(0x1400), "plus searches, and l finds what went up");
    At<u32>(0x1400) = 650;
    PressButton(HidNpadButton_R);
    Check(g_Link.Status.MatchCount == 1 && g_Link.Status.Shown[0].Value == 650, "r finds what went down");
    PressFirstMatch();
    Type("5");
    const ImGuiID digit = ImGui::GetCurrentContext()->NavId;
    PressButton(HidNpadButton_L);
    const bool is_frozen = g_Pad.Freeze && is_at(digit);
    PressButton(HidNpadButton_Plus);
    At<u32>(0x1400) = 1;
    Frames(5);
    Check(is_frozen && At<u32>(0x1400) == 5, "l freezes a number, and the highlight stays at the digits");
    PressCheat("Change");
    PressButton(HidNpadButton_X);
    const u64 page = g_Menu.Page;
    PressButton(HidNpadButton_R);
    const u64 next_page = g_Menu.Page;
    PressButton(HidNpadButton_L);
    Check(!IsPadOpen() && g_Menu.Viewed == (u64)&At<u32>(0x1400) && next_page == page + 128 && g_Menu.Page == page, "x shows the memory around it, l and r go up and down");
    PressButton(HidNpadButton_B);
    PressCheat("Remove");

    // the last find left the focus at a button that isn't there anymore
    Find(0, "1234");
    Check(HasFocus("/matches_", "###0"), "the first number that is found gets the focus");
    PressButton(HidNpadButton_Down);
    PressButton(HidNpadButton_B);
    PressButton(HidNpadButton_A);
    const bool can_choose = IsPadOpen();
    PressPad("Change");
    PressMatch(1);
    PressPad("Change");
    Check(can_choose, "a controller can choose one, b doesn't take the focus away");
    const auto is_at_same = [] { return ImGui::GetCurrentContext()->NavId == InMenu("Same"); };
    for (int i = 0; i < 20 && !HasFocus("/cheats_", "Change", 0); i++)
        PressButton(HidNpadButton_Down);
    PressButton(HidNpadButton_Right);
    const bool at_remove = HasFocus("/cheats_", "Remove", 0);
    PressButton(HidNpadButton_A);
    Check(at_remove && g_Link.Command.Edits[0].Address == 0 && HasFocus("/cheats_", "Remove", 1), "after one was removed, the next one gets the focus");
    PressButton(HidNpadButton_Up);
    for (int i = 0; i < 3; i++)
        PressButton(HidNpadButton_Right);
    g_HelperPaused = true;
    const bool at_same = is_at_same();
    PressButton(HidNpadButton_A);
    PressButton(HidNpadButton_A);
    const bool was_searching = Cheats_IsSearching() && g_Menu.HasMatches;
    g_HelperPaused = false;
    Frames(10);
    Check(at_same && was_searching && is_at_same(), "pressing a search twice doesn't start over, and it can be pressed again afterwards");
    for (int i = 0; i < 9; i++)
        At<u32>(0x800 + i * 0x40) = 4321, At<u32>(0xC00 + i * 0x40) = 8765;
    Find(0, "4321");
    CheatEdit before[CheatEditCount];
    memcpy(before, g_Link.Command.Edits, sizeof(before));
    for (int i = 0; i < 9; i++)
    {
        PressMatch(i);
        PressPad("Change");
    }
    Find(0, "8765");
    PressMatch(0);
    const bool is_full = !IsPadOpen() && std::none_of(g_Link.Command.Edits, g_Link.Command.Edits + CheatEditCount, [](const CheatEdit& edit) { return edit.Address == 0; });
    list = GetList("/matches_");
    const float scroll = list->Scroll.y;
    for (int i = 0; i <= 10; i++)
        Frames(1, { .Touching = true, .TouchX = list->Pos.x + 50, .TouchY = list->Pos.y + 50 + i * 10 });
    Frames(5);
    Check(is_full && list->Scroll.y <= scroll - 80, "the list can also be dragged if no more numbers can be changed");
    for (int i = 0; i < CheatEditCount; i++)
        if (before[i].Address == 0)
            Press(ImHashStr("Remove", 0, ImGui::GetIDWithSeed(i, GetList("/cheats_")->ID)));
    Find(1, "100000");

    OpenTab("Cheat codes");
    WriteCodes("{Master}\n04000000 00000500 00000001\n[One]\n04000000 00000504 00000002\n[Two]\n04000000 00000508 1\n");
    Frames(5);
    const bool is_early = GetList("/codes_") != nullptr;
    g_Ns += 5000000000;
    Ui_Reopen();
    Frames(5);
    PressCode(1);
    Check(!is_early && At<u32>(0x500) == 1 && At<u32>(0x504) == 2, "cheat codes from a file that is new since the menu was closed can be turned on");
    const int frozen = std::count_if(std::begin(g_Link.Command.Edits), std::end(g_Link.Command.Edits), [](const CheatEdit& edit) { return edit.Address != 0 && edit.Frozen; });
    const std::string count = std::to_string(frozen + 1) + " on";
    const bool is_counted = Describe() == count;
    Cheats_Update(0); // it forgets the game, like after a restart
    Check(is_counted && Describe() == count && g_OnCount == frozen + 1, "the list of plugins shows how many are on, also those from before the plugin was restarted");
    PressCode(2);
    PressCode(1);
    At<u32>(0x504) = 0;
    Frames(5);
    Check(!CodeList_Get().Cheats[2].IsOn && At<u32>(0x504) == 0, "and off, but not the ones with a mistake");

    std::string many = "{Master}\n04000000 00000500 00000001\n[One]\n04000000 00000504 00000002\n";
    for (int i = 0; i < 2000; i++)
        many += "[Another]\n04000000 0000050C 00000003\n";
    WriteCodes(many.c_str());
    g_Ns += 5000000000;
    Ui_Reopen();
    Frames(5);
    const ImGuiWindow* codes = GetList("/codes_");
    Check(codes->ContentSize.y == 2001 * CodeHeight && ImGui::GetDrawData()->TotalVtxCount < 10000, "a long list only draws what is shown");
    const ImGuiWindow* window = ImGui::FindWindowByName("Cheats");
    const float width = window->Size.x;
    Check(codes->Size.x > Width && codes->Pos.x + codes->Size.x + Theme::WindowPadding == window->Pos.x + width, "its rows are as wide as the search above, and the scrollbar is next to them");
    for (int i = 0; i < 40 && !HasFocus("/codes_", "##code", 1); i++)
        PressButton(HidNpadButton_Down);
    PressButton(HidNpadButton_A);
    Check(CodeList_Get().Cheats[1].IsOn, "a controller can turn them on");
    static constexpr struct { int X, Y; } o = { 8, 1 }, n = { 5, 3 }, e = { 2, 1 };
    const auto search_for = [](const auto&... keys)
    {
        Press(ImHashStr("##Search", 0, InMenu("Search")));
        for (const auto& [x, y] : { keys... })
        {
            Frames(2, { .Touching = true, .TouchX = 180.0f + x * 92, .TouchY = 394.0f + y * 68 });
            Frames(2);
        }
        PressButton(HidNpadButton_Plus);
    };
    search_for(o, n, e);
    PressButton(HidNpadButton_Down);
    const bool was_found = codes->ContentSize.y == CodeHeight && HasFocus("/codes_", "##code", 1);
    Check(window->Size.x == width, "a search doesn't change the width of the window");
    PressButton(HidNpadButton_A);
    Check(was_found && !CodeList_Get().Cheats[1].IsOn, "one that was searched for can be turned off");
    PressCode(1);
    Press(ImHashStr("##clear", 0, InMenu("Search")));
    Check(CodeList_Get().Cheats[1].IsOn && codes->ContentSize.y == 2001 * CodeHeight, "and all are shown again");
    Press(ImHashStr("##Search", 0, InMenu("Search")));
    PressButton(HidNpadButton_Minus);
    PressButton(HidNpadButton_Down);
    Check(HasFocus("/codes_", "##code", 1), "a controller gets from the search to the list, also if nothing was typed");
    const auto drag = [&](float distance)
    {
        const float x = codes->Pos.x + 50, y = codes->Pos.y + 22;
        for (int i = 0; i <= 10; i++)
            Frames(1, { .Touching = true, .TouchX = x, .TouchY = y + distance * i / 10 });
        Frames(5);
    };
    drag(-16); // ends on the same one
    drag(-100);
    const float list_scroll = codes->Scroll.y;
    drag(200);
    Check(list_scroll >= 80 && codes->Scroll.y == 0 && ImGui::FindWindowByName("Cheats")->ScrollMax.y == 0, "a drag moves the list, and the menu around it fits on the screen");
    const auto& all = CodeList_Get().Cheats;
    Check(all[1].IsOn && std::count_if(all.begin(), all.end(), [](const ListedCheat& cheat) { return cheat.IsOn; }) == 1, "and doesn't choose one");
    Find(1, "100000");

    PressFirstMatch();
    const bool was_open = IsPadOpen();
    // the overlay closes the menu when a game ends
    StartGame(6);
    Ui_Reopen();
    Frames(10);
    Type("7");
    PressPad("Change");
    Check(!CodeList_Get().Cheats[1].IsOn && At<u32>(0x504) == 0, "in the next game, they are off");
    Check(g_Menu.ShowsCodes && HasFocus("/codes_", "##code", 1), "a game with cheat codes starts with them, and the first one gets the focus");
    Press(InMenu("Save"));
    Press(InMenu("Load"));
    Check(!CodeList_Get().Cheats[1].IsOn && CodeList_Get().Saved.empty(), "without any on or saved, there is nothing to save or load");
    PressCode(1);
    g_CanSave = false;
    Press(InMenu("Save"));
    const bool has_failed = g_Menu.HasSaveFailed && CodeList_Get().Saved.empty();
    g_CanSave = true;
    PressButton(HidNpadButton_Y);
    Check(has_failed && !g_Menu.HasSaveFailed && CodeList_Get().IsSaved, "it says if saving failed, and a controller can save again");
    PressCode(1);
    PressButton(HidNpadButton_X);
    PressButton(HidNpadButton_X);
    Check(CodeList_Get().Cheats[1].IsOn && At<u32>(0x504) == 2, "and load them, also if the button is pressed twice");
    Check(HasFocus("/codes_", "##code", 1), "the highlight stays in the list");
    const auto fits = [] { return ImGui::FindWindowByName("Cheats")->ScrollMax.y == 0; };
    static constexpr char saved[] = "sdmc:/config/nx2-imgui-cheats/0102030405060708.txt";
    const auto write_saved = [](const char* text)
    {
        if (FILE* f = fopen(saved, "wb"))
        {
            fputs(text, f);
            fclose(f);
        }
    };
    const auto is_saved = [](const char* text)
    {
        char now[64] = "";
        if (FILE* f = fopen(saved, "rb"))
        {
            now[fread(now, 1, sizeof(now) - 1, f)] = 0;
            fclose(f);
        }
        return strcmp(now, text) == 0;
    };
    char valid[16];
    snprintf(valid, sizeof(valid), "%08X\n", CodeList_Get().Cheats[1].Id);
    write_saved("0000000g\n");
    StartGame(8);
    Ui_Reopen();
    Frames(10);
    PressCode(2);
    for (const char* name : { "Save", "Load" })
        Press(InMenu(name));
    for (const u64 button : { HidNpadButton_Y, HidNpadButton_X, HidNpadButton_Plus })
        PressButton(button);
    Check(is_saved("0000000g\n") && CodeList_Get().Cheats[2].IsOn && fits(), "a damaged selection can't be replaced or loaded, and what is wrong with it fits");
    PressCode(2);
    PressCode(1);
    PressCode(1);
    PressCode(2);
    Check(!CodeList_Get().Cheats[1].IsOn && CodeList_Get().Cheats[2].IsOn, "cheats can still be turned on and off");
    write_saved(valid);
    PressButton(HidNpadButton_Plus);
    const bool only_read = !CodeList_Get().Cheats[1].IsOn && CodeList_Get().Cheats[2].IsOn && CodeList_Get().Saved.size() == 1;
    PressButton(HidNpadButton_Plus);
    const bool is_kept = is_saved(valid);
    PressButton(HidNpadButton_X);
    Check(only_read && is_kept && CodeList_Get().Cheats[1].IsOn && !CodeList_Get().Cheats[2].IsOn, "after it's corrected, plus reads it again, and only then x loads it");
    write_saved("0000000g\n");
    CodeList_RetrySaved();
    Frames(2);
    // the list is too long to get to it with the d-pad here
    ImGui::FocusWindow(ImGui::FindWindowByName("Cheats"));
    ImGui::SetNavID(InMenu("Retry"), ImGuiNavLayer_Main, 0, ImRect(0, 0, 10, 10));
    Frames(2);
    const auto get_on = []
    {
        std::vector<u32> ids;
        for (const ListedCheat& cheat : CodeList_Get().Cheats)
            if (cheat.IsOn)
                ids.push_back(cheat.Id);
        return ids;
    };
    const auto on = get_on();
    PressButton(HidNpadButton_A);
    const bool stays = !CodeList_Get().CanUseSaved() && ImGui::GetCurrentContext()->NavId == InMenu("Retry");
    write_saved(valid);
    PressButton(HidNpadButton_A);
    const bool is_read = CodeList_Get().CanUseSaved() && ImGui::GetCurrentContext()->NavId == InMenu("Cheat codes");
    PressButton(HidNpadButton_A);
    Check(stays && is_read && get_on() == on && g_Menu.ShowsCodes, "pressing retry twice with a doesn't change a cheat");
    PressCode(1);
    Check(was_open && !IsPadOpen() && At<float>(0x300) == 0.0f && g_Link.Command.Edits[0].Address == 0, "the pad of the last game doesn't come back in the next one");
    search_for(n, n);
    const ImVec2 empty = GetList("/codes_")->Pos;
    Frames(2, { .Touching = true, .TouchX = empty.x + 100, .TouchY = empty.y + 100 });
    Frames(6);
    Check(GetList("/codes_")->ScrollMax.y == 0 && ImGui::GetFocusID() != 0, "if nothing is found, a tap there doesn't take the focus away");

    for (int i = 0; i < 10; i++)
        At<u32>(0x3000 + i * 8) = 4242;
    Find(0, "4242");
    for (int i = 0; i < CheatEditCount; i++)
    {
        PressMatch(i);
        PressPad("Change");
    }
    const bool fits_results = FindEdit(g_Link.Command, 0) < 0 && fits();
    PressMatch(0);
    PressPad("View memory");
    Check(fits_results && g_Menu.Viewed != 0 && fits(), "the menu also fits on the screen when all slots are in use");

    g_HasHelper = false;
    const int made_mods = g_MadeMods;
    Check(made_mods == 3, "the helper of a game is made a mod once");
    StartGame(7);
    Frames(10);
    Check(g_Menu.Install == Install_None, "a game without the helper needs it");
    g_Install = Install_Off;
    g_Ns += 5000000000;
    Ui_Reopen();
    Frames(5);
    Check(g_Menu.Install == Install_Off, "it notices what the mod plugin did while the menu was closed");
    Press(InMenu("Turn on"));
    Check(g_Install == Install_Added && g_Menu.Install == Install_Added && !g_Menu.HasError, "a helper that is off can be turned on");
    g_HasHelper = true;
    Frames(50);
    Check(g_MadeMods == made_mods + 1, "one that is only found later is made a mod too");
    g_Status.GamePid = 0;
    Frames(10);
    const int last_backs = g_Backs;
    PressButton(HidNpadButton_B);
    Check(g_Backs == last_backs + 1, "b leaves the menu without a game too");
    PressButton(HidNpadButton_A);
    const bool only_asks = g_Removals == 0;
    PressButton(HidNpadButton_A);
    Check(only_asks && g_Removals == 1 && g_Menu.WasRemoved, "the helper isn't removed from all games by one press");
    return CheckResult();
}
