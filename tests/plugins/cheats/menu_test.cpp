// presses the buttons of the cheat menu, with the real helper and a fake game

#include "../../check.h"
#define main RunPlugin
#include "../../../plugins/cheats/main.cpp"
#undef main
#include "helper/search.h"
#include "imgui_internal.h"
#include "nx2-imgui/game.h"
#include "ui.h"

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
int Install_RemoveAll(const HelperFile&) { return 0; }
static int g_MadeMods;
void Install_MakeMod(u64, const HelperFile&) { g_MadeMods++; }
void Overlay_Log(const char*, ...) {}
const OverlayStatus& Overlay_GetStatus() { return g_Status; }
Result Overlay_Run(const OverlayInfo&) { return 0; }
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

static void Find(int type, const char* number)
{
    Press(InMenu("Start over"));
    g_Menu.Type = type;
    Press(InMenu("Enter the number"));
    Type(number);
    PressPad("Search");
}

int main()
{
    Ui_Init();
    g_Status.Height = 720;
    StartGame(5);
    Frames(5);

    Press(InMenu("Enter the number"));
    Type("120");
    for (int i = 0; i < 3; i++)
        PressPad("Delete");
    Check(IsPadOpen() && g_PadResizes == 0, "the pad doesn't flicker when it opens or while typing");
    Type("120");
    PressPad("Search");

    At<u32>(0x100) = At<u32>(0x200) = 5;
    Find(0, "5");
    At<u32>(0x100) = 6;
    Press(InMenu("Went up"));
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
    Frames(2, { .Touching = true, .TouchX = x, .TouchY = y });
    Frames(5);
    Check(IsPadOpen(), "and so can a tap");
    PressPad("Change");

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
    for (int i = 0; i < 20 && !HasFocus("/cheats_", "##freeze", 0); i++)
        PressButton(HidNpadButton_Down);
    PressButton(HidNpadButton_Right);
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
    Find(1, "100000");

    PressFirstMatch();
    const bool was_open = IsPadOpen();
    // the overlay closes the menu when a game ends
    StartGame(6);
    Ui_Reopen();
    Frames(10);
    Type("7");
    PressPad("Change");
    Check(was_open && !IsPadOpen() && At<float>(0x300) == 0.0f && g_Link.Command.Edits[0].Address == 0, "the pad of the last game doesn't come back in the next one");

    g_HasHelper = false;
    const int made_mods = g_MadeMods;
    Check(made_mods == 2, "the helper of a game is made a mod once");
    StartGame(7);
    Frames(10);
    Check(g_Menu.Install == Install_None, "a game without the helper needs it");
    g_Install = Install_Off;
    g_Ns += 5000000000;
    Ui_Reopen();
    Frames(5);
    Check(g_Menu.Install == Install_Off, "it notices what the mod plugin did while the menu was closed");
    Press(InMenu("Turn it on"));
    Check(g_Install == Install_Added && g_Menu.Install == Install_Added && !g_Menu.HasError, "a helper that is off can be turned on");
    g_HasHelper = true;
    Frames(50);
    Check(g_MadeMods == made_mods + 1, "one that is only found later is made a mod too");
    return CheckResult();
}
