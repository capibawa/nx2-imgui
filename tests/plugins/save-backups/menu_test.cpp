// presses the buttons of the save backups menu, with a fake console. the thread runs once for each picture

#include "../../check.h"
#include <algorithm>
#define main RunPlugin
#include "../../../plugins/save-backups/main.cpp"
#undef main
#include "../../../plugins/save-backups/manager.cpp"
#include "fake_console.h"
#include "imgui_internal.h"
#include "ui.h"

static constexpr u64 Rally = 0x0100000000010000, Umberfall = 0x0100000000020000, Bay = 0x0100000000030000;

void Overlay_Log(const char*, ...) {}
Result Overlay_Run(const OverlayInfo&) { return 0; }
static int g_Backs;
void Overlay_GoBack() { g_Backs++; }
static std::string g_Message; // the last notification
static OverlayNotificationType g_MessageType;
static Result g_NotifyResult;
Result Overlay_Notify(const OverlayNotification& notification)
{
    g_Message = std::string(notification.Title) + ", " + notification.Text;
    g_MessageType = notification.Type;
    return g_NotifyResult;
}
static std::string g_Config;
bool Overlay_LoadSettings(char* out, size_t size) { return (size_t)snprintf(out, size, "%s", g_Config.c_str()) < size; }
bool Overlay_SaveSettings(const char* text) { g_Config = text; return true; }

static ImGuiWindow* GetWindow(const char* name)
{
    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
        if (window->Active && strncmp(window->Name, name, strlen(name)) == 0)
            return window;
    return nullptr;
}

static void (*g_Draw)() = DrawMenu;
static bool g_IsThreadStuck;
static void Frame(const InputState& in)
{
    g_Ns += 50000000;
    if (!g_IsThreadStuck)
        RunOnce();
    Ui_Draw(in, { .Width = 1920, .Height = 1080 }, g_Draw);
    for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
        texture->SetStatus(ImTextureStatus_OK);
}
static void Frames(int count)
{
    while (count-- > 0)
        Frame({});
}
// all of the text that is drawn
static std::string GetText()
{
    static std::string text;
    g_Draw = []
    {
        ImGui::LogToBuffer();
        DrawMenu();
        text = ImGui::GetCurrentContext()->LogBuffer.c_str();
        ImGui::LogFinish();
    };
    Frame({});
    g_Draw = DrawMenu;
    return text;
}
static bool Shows(const char* part) { return GetText().find(part) != std::string::npos; }
static void PressButton(u64 button)
{
    Frame({ .Buttons = button });
    Frames(4);
}
static void Press(ImGuiID id)
{
    ImGui::ActivateItemByID(id);
    Frames(4);
}
static void Press(const char* label) { Press(ImHashStr(label, 0, GetWindow(Title)->ID)); }
static void PressInDialog(const char* label) { Press(ImHashStr(label, 0, GetWindow("Restore this backup?")->ID)); }
static ImGuiWindow* GetList() { return GetWindow("Save Backups/"); }
static ImGuiID GetGameRow(u64 id)
{
    const void* pointer = (const void*)id;
    return ImHashStr("row", 0, ImHashData("", 0, ImHashData(&pointer, sizeof(pointer), GetList()->ID)));
}
static ImGuiID GetBackupRow(const BackupPlace& place)
{
    const std::string id = std::to_string(place.Id) + place.Key + place.Name;
    return ImHashStr("row", 0, ImHashData(id.c_str(), id.size(), GetList()->ID));
}
static void Open()
{
    g_Ns += 5000000000;
    OpenMenu();
    Frames(4);
}
static std::string GetFooter() { return GetFooterText(g_Manager, g_Page == Page_Games ? 0 : g_Game, {}).Text; }
static BackupPlace GetPlace(size_t index)
{
    const std::vector<Row> rows = GetRows(FindGame(g_Manager, Rally));
    return index < rows.size() ? rows[index].Place : BackupPlace();
}
static void SetSave(const char* text) { g_Saves[0].Now = g_Saves[0].Committed = { { "/save", text } }; }

static void TestTexts()
{
    const std::string now = "2026-03-01 19.05.12";
    Check(GetTimeText("2026-03-01 09.05.00", now) == "Today, 09:05" && GetTimeText("2026-02-28 22.41.00", now) == "Yesterday, 22:41", "today and yesterday");
    Check(GetTimeText("2026-02-27 21.15.00-2", now) == "Feb 27, 21:15" && GetTimeText("2025-12-27 21.15.00", now) == "Dec 27 2025, 21:15", "other days");
    Check(GetTimeText("2026-03-01 09.05.00", now, true) == "today at 09:05" && GetTimeText("mine", now) == "mine", "in a sentence, and other names");
    for (const u64 id : { 0x0100EE5021C9E000, 0x010042D022AEA000, 0x0100C9100B06A000, 0x0100B4B00F9F6000, 0x0100C3601518C000, 0x0100D71004694000, 0x0100C0501396E000, 0x0100CD801CE5E000 })
        Check(CanStartKaihen({ .Place = { id } }), "it warns about all games that can start kaihen");
    Check(!CanStartKaihen({ .Place = { 0x0100C9100B06A000 }, .Tool = "SeedSwap" }) && !CanStartKaihen({ .Place = { Rally } }), "but not about others, or one that is in their place");
    Check(GetTimeText("2026-03-01 09.05.00", "") == "Mar 1 2026, 09:05", "without the clock");
    Check(GetMinutesText(25) == "25 min" && GetMinutesText(60) == "1 h" && GetMinutesText(150) == "2 h 30 min", "how long");
}

static void TestPages()
{
    g_IsThreadStuck = true;
    Open();
    Check(!g_Manager.IsRead && g_Page == Page_Games, "it can open before the sd card was read");
    g_IsThreadStuck = false;
    Frames(4);
    Check(g_Manager.IsRead && g_Manager.Games.empty(), "there are no backups yet");
    Press("Back up all");
    Check(g_Manager.Games.size() == 3 && GetFooter() == "3 saves backed up.", "all games are backed up");
    Press("Back up all");
    Check(GetFooter() == "Nothing new to back up.", "and not again");
    const float top = GetWindow(Title)->Pos.y;
    Press(GetGameRow(Rally));
    Check(g_Page == Page_Backups && g_Game == Rally, "a game opens its backups");
    Check(GetWindow(Title)->Pos.y == top, "the window stays where it is, although this page has another height");
    SetSave("second");
    g_Clock += 3600;
    Press("Back up now");
    Check(GetFooter() == "Save backed up." && GetRows(FindGame(g_Manager, Rally)).size() == 2, "it can be backed up there");
    Press("Back");
    Press(GetGameRow(Umberfall));
    Check(GetFooter().empty(), "the message is gone at another game");
    g_Manager.Last = { .Type = Task_Closed, .Result = Outcome_Done, .Id = Rally, .Game = "Pepper Rally" };
    Check(GetFooter().empty(), "and a new one isn't shown there");
    g_Manager.Last = {};
    Press("Back");
    Press(GetGameRow(Rally));
    const BackupPlace first = GetPlace(1);
    Press(GetBackupRow(first));
    Check(g_Page == Page_Backup && g_Backup == first, "a backup opens");
    Check(g_Manager.Last.Type == Task_None, "without a message about another one");
    const int backs = g_Backs;
    PressButton(HidNpadButton_B);
    Check(g_Page == Page_Backups && ImGui::GetFocusID() == GetBackupRow(first), "b goes back to it");
    PressButton(HidNpadButton_B);
    Check(g_Page == Page_Games && ImGui::GetFocusID() == GetGameRow(Rally) && g_Backs == backs, "and to its game");
    PressButton(HidNpadButton_B);
    Check(g_Backs == backs + 1, "and then out of the menu");
}

static void TestRestore()
{
    Open();
    Check(GetFooter().empty(), "the last message is gone");
    Press(GetGameRow(Rally));
    const BackupPlace first = GetPlace(1);
    Press(GetBackupRow(first));
    Press("Restore");
    Check(GetWindow("Restore this backup?") != nullptr, "it asks before restoring");
    PressButton(HidNpadButton_B);
    Check(GetWindow("Restore this backup?") == nullptr && g_Page == Page_Backup && *g_Saves[0].Committed["/save"] == "second", "b only closes the question");
    Press("Restore");
    PressButton(HidNpadButton_A);
    Check(*g_Saves[0].Committed["/save"] == "second", "and a does too, as cancel has the focus");
    Press("Restore");
    PressInDialog("Restore");
    Check(g_Page == Page_Backups && *g_Saves[0].Committed["/save"] == "first" && GetFooter().starts_with("Backup restored. Your old save is in\nthe backup from today at "), "then it's restored, and says where the old save is");

    Press(GetBackupRow(first));
    Press("Restore");
    g_Program = Rally;
    Frames(20);
    PressInDialog("Restore");
    Check(g_Manager.Last.Type == Task_None && g_Page == Page_Backup, "not if the game was started meanwhile");
    PressInDialog("Cancel");
    Press("Restore");
    Check(GetWindow("Restore this backup?") == nullptr, "or while it runs");
    g_Program = 0;
    Frames(20);
}

static void TestBackup()
{
    Open();
    Press(GetGameRow(Rally));
    const BackupPlace first = GetPlace(1);
    Press(GetBackupRow(first));
    Press("Keep this backup");
    Check(Backups_Find(g_Manager.Games, first)->IsKept && Backups_Find(g_Library, first)->IsKept && g_Page == Page_Backup, "a backup is kept");
    Press("###Delete");
    Check(Backups_Find(g_Manager.Games, first) != nullptr, "deleting asks first");
    Press("###Delete");
    Check(Backups_Find(g_Manager.Games, first) == nullptr && Backups_Find(g_Library, first) == nullptr && g_Page == Page_Backups, "then it's gone");
    Check(FindGame(g_Manager, Rally) != nullptr, "the game has another one");
    Press(GetBackupRow(GetPlace(0)));
    strcpy(g_Search.Text, "rally");
    Press("###Delete");
    Press("###Delete");
    Check(g_Page == Page_Games && FindGame(g_Manager, Rally) == nullptr && g_Search.Text[0] == 0, "after the last one, the list of games is shown");
    Press("Back up all");
    Check(GetRows(FindGame(g_Manager, Rally)).size() == 1, "and another one can be made from there");
}

static void Tap(float x, float y)
{
    Frame({ .Touching = true, .TouchX = x, .TouchY = y });
    Frames(4);
}
static void TapKey(int x, int y) { Tap(138 + x * 92 + 42, 364 + y * 68 + 30); }
static void PressOk() { TapKey(9, 4); }

static void TestNames()
{
    Open();
    Press(GetGameRow(Rally));
    const BackupPlace place = GetPlace(0);
    const auto get = [&] { return *Backups_Find(g_Library, place); };
    const std::string time = GetTimeText(place.Name, g_Manager.Now);
    Press(GetBackupRow(place));
    Press("##Name");
    TapKey(3, 0);
    Check(get().Label.empty(), "a name isn't used before all of it was typed");
    TapKey(6, 0);
    PressOk();
    Check(get().Label == "47" && get().IsKept && g_Page == Page_Backup, "a backup can have a name, and is kept then");
    Press("Keep this backup");
    Check(get().Label == "47" && !get().IsKept, "it doesn't have to be");
    Press("##Name");
    TapKey(0, 0);
    PressOk();
    Check(get().Label == "471" && !get().IsKept, "changing the name doesn't change that");
    Press("##Name");
    for (int i = 0; i < 3; i++)
        TapKey(10, 0);
    PressOk();
    Check(get().Label.empty() && GetTimeText(place.Name, g_Manager.Now) == time, "it can be removed");
}

static void TestGames()
{
    g_Program = Umberfall;
    Open();
    Frames(20);
    std::vector<ListedGame> games = GetGames(g_Manager);
    SortGames(g_Manager, &games);
    Check(games.size() == 3 && games[0].Id == Umberfall && games[1].Id == Bay, "the running game is first, then the others by name");
    g_Program = Bay;
    Frames(20);
    std::find_if(g_Manager.Games.begin(), g_Manager.Games.end(), [](const GameBackups& game) { return game.Id == Umberfall; })->Saves[0].Backups[0].Made = Reason_Closed;
    g_Manager.Playing = 0;
    games = GetGames(g_Manager);
    SortGames(g_Manager, &games);
    Check(games[0].Id == Umberfall && games[1].Id != Umberfall, "or the one that was played last");
    g_Manager.Playing = Bay;
    Open();
    Press(GetGameRow(Bay));
    const int tasks = g_Manager.Last.Type;
    Press("Back up now");
    Check(tasks == Task_None && g_Manager.Last.Type == Task_None, "it can't be backed up while it runs");
    Press("Back");
    Press("Back up all");
    Check(GetFooter() == "Nothing new to back up.\nClose your game to back it up too.", "backing up all says that it's left out");
    g_Program = 0x0100000000040000;
    Open();
    Frames(20);
    Check(GetGames(g_Manager).size() == 4 && GetGames(g_Manager).back().Count == 0 && !GetGames(g_Manager).back().Name.empty(), "a running game is listed without backups too");
    Press(GetGameRow(0x0100000000040000));
    Check(g_Page == Page_Backups && GetName(g_Manager, g_Game) == "Lantern Bay", "and opens");
    g_Program = 0;
    Frames(20);
}

static void TestSettings()
{
    Open();
    Press("Settings");
    Check(g_Page == Page_Settings, "the settings open");
    Press("Back up when a game closes");
    Check(!g_Settings.BacksUp && !g_WantedSettings.BacksUp && g_Config.find("on_close = 0") != std::string::npos, "a change is used and saved");
    Press("Back up when a game closes");
    Press("Games to back up");
    Check(g_Page == Page_Chosen, "the games open");
    Press(GetGameRow(Umberfall));
    Check(g_WantedSettings.IsLeftOut(Umberfall) && g_Config.find("leave_out = 0100000000020000") != std::string::npos, "one is left out");
    PressButton(HidNpadButton_B);
    Check(g_Page == Page_Settings, "b goes back to the settings");
    g_Settings.Count = 7;
    Frames(2);
    Check(g_Settings.Count == 7, "another count from the file stays");
    g_Settings.Count = 20;
}

static void TestIncomplete()
{
    Open();
    Press(GetGameRow(Rally));
    SetSave("half");
    g_Clock += 3600;
    g_LosesWrites = true;
    Press(GetBackupRow(GetPlace(0)));
    Press("Restore");
    PressInDialog("Restore");
    g_LosesWrites = false;
    Check(GetFooter() == IncompleteText, "it says that a save is incomplete");
    Open();
    const auto is_incomplete = [] { return IsIncomplete(*FindGame(g_Manager, Rally)); };
    Check(is_incomplete(), "also when the menu is opened again");
    g_Program = Rally;
    Frames(20);
    g_Program = 0;
    Frames(20);
    Check(is_incomplete() && GetFooter() == "Save incomplete\nPepper Rally", "or the game was started");
    g_Program = Rally;
    Frames(20);
    SetSave("half");
    g_Program = 0;
    Frames(20);
    Check(!is_incomplete(), "until it has saved");
}

// a game is closed while the menu is open, and backed up without being asked
static void TestClosed()
{
    const auto run = [](u64 id) { g_Program = id; Frames(20); };
    run(0);
    Open();
    Press("Back up all");
    run(Rally);
    Manager_Dismiss();
    run(0);
    Check(GetFooter().empty(), "if nothing has changed, there's no message about it");
    run(Rally);
    Press("Back up all");
    Check(GetFooter() == "Nothing new to back up.\nClose your game to back it up too.", "a running game is left out");
    run(0);
    Check(GetFooter() == "Nothing new to back up.", "once it's closed, that isn't said anymore, and the answer stays");
    run(Rally);
    Press("Back up all");
    SetSave("closed");
    g_Clock += 3600;
    run(0);
    Check(GetFooter() == "1 save backed up.", "or it's counted too");
    run(Rally);
    Press(GetGameRow(Umberfall));
    Press("Back up now");
    run(0);
    Check(GetFooter() == "There's a backup of this save already.", "the answer for one game stays too");
    run(Rally);
    SetSave("full");
    g_Clock += 3600;
    g_Manager.Last = { .Type = Task_Make, .Result = Outcome_Same, .Id = Umberfall, .Game = "Umberfall" };
    Finish({ .Type = Task_Closed, .Result = Outcome_CardFull, .Id = Rally, .Game = "Pepper Rally" }, false);
    Check(g_Manager.Last.Result == Outcome_CardFull, "but not if backing up the closed one failed");
    Manager_Dismiss();
    run(0);
}

// the space in the list of games, where all of them can be shown
static void TestWidths()
{
    static constexpr size_t max = 39;
    bool ok = true;
    for (const TaskType type : { Task_Make, Task_MakeAll, Task_Restore, Task_Edit, Task_Delete })
        for (int result = 0; result <= Outcome_Failed; result++)
            for (const int count : { 0, 1, 2, 100, 101 })
            {
                const std::string text = GetReportText({ .Type = type, .Result = (Outcome)result, .Game = "Game", .OldSave = "2025-12-27 21.15.00", .Done = count, .Failed = count / 2, .Skipped = count == 101 ? count : 0, .Replaced = count }, "2026-01-01 00.00.00").Text;
                const size_t end = text.find('\n');
                const bool fits = std::min(end, text.size()) <= max && (end == std::string::npos || (text.size() - end - 1 <= max && text.find('\n', end + 1) == std::string::npos));
                if (!fits)
                    printf("     %s\n", text.c_str());
                ok = ok && fits;
            }
    Check(ok, "all messages fit");
}

static void TestSearch()
{
    g_Draw = DrawMenu;
    Open();
    Check(GetList()->ContentSize.y < 4 * Theme::RowHeight, "a few games");
    g_IsThreadStuck = true;
    for (u64 i = 0; i < 80; i++)
        g_Manager.Games.push_back({ 0x0100000001000000 + (i << 16), { { .Key = "a", .Backups = { { .Name = "2026-01-01 00.00.00", .Game = "Game " + std::to_string(i) } } } } });
    Frames(2);
    const float height = GetWindow(Title)->Size.y, all = GetList()->ContentSize.y;
    Frames(4);
    const float top = GetWindow(Title)->Pos.y;
    Press("Settings");
    Check(g_Page == Page_Settings && GetWindow(Title)->Pos.y == top, "the window stays where it is, also after the highest page");
    PressButton(HidNpadButton_B);
    strcpy(g_Search.Text, "game 42");
    Frames(2);
    Check(GetWindow(Title)->Size.y == height && all > 80 * Theme::RowHeight && GetList()->ContentSize.y < 2 * Theme::RowHeight, "many can be searched, and the window stays as high");
    Press(GetGameRow(0x0100000001000000 + (42ul << 16)));
    Check(g_Page == Page_Backups && GetName(g_Manager, g_Game) == "Game 42", "what was found opens");
    PressButton(HidNpadButton_B);
    Check(g_Search.Text[0] != 0, "the search is still there after going back");
    g_IsThreadStuck = false;
    Open();
    Check(g_Search.Text[0] == 0, "but not when the menu is opened again");
}

static void TestWrongSettings()
{
    g_Config = "count = 1000\n";
    Start();
    Check(g_WantedSettings.Count == 0, "with a mistake in the settings, no backup is deleted");
    Settings many;
    for (u64 i = 0; i < 300; i++)
        many.LeftOut.push_back(0x0100000000000000 + (i << 16));
    g_Config = Settings_Format(many);
    Start();
    Check(g_Settings == many, "a lot of games can be left out");
}

static void TestMessages()
{
    g_Message.clear();
    SetSave("third");
    g_Clock += 3600;
    g_Program = Rally;
    Frames(20);
    g_Program = 0;
    Frames(20);
    g_Page = Page_Games;
    Check(GetFooter() == "Save backed up\nPepper Rally", "the list of games says which one was backed up");
    Check(g_Message == "Save backed up, Pepper Rally" && g_MessageType == OverlayNotification_Good && std::string(Describe()) == "On", "there's a notification after a game was closed");
    g_Message.clear();
    g_WantedSettings.ShowsMessages = false;
    SetSave("fourth");
    g_Clock += 3600;
    g_Program = Rally;
    Frames(20);
    g_Program = 0;
    Frames(20);
    Check(g_Message.empty() && GetRows(FindGame(g_Manager, Rally)).front().What->Made == Reason_Closed, "it can be turned off");
    g_WantedSettings.ShowsMessages = true;
    const auto close_game = [](const char* save)
    {
        SetSave(save);
        g_Clock += 3600;
        g_Program = Rally;
        Frames(20);
        g_Program = 0;
        Frames(20);
        Manager_Dismiss();
        Frames(1);
    };
    g_NotifyResult = MAKERESULT(Module_Libnx, LibnxError_BadInput);
    close_game("fifth");
    Check(GetFooter() == "Messages after a game was closed\nneed nx2-imgui 0.13.0 or later.", "the menu says if nx2-imgui is too old for them");
    g_NotifyResult = 0;
    close_game("sixth");
    Check(GetFooter().find("0.13.0") == std::string::npos, "until it's updated");
    // the menu can be closed before it's done
    Report report = { .Type = Task_MakeAll, .Result = Outcome_Done, .Done = 2 };
    Check(!HasFailed(report) && std::string(GetShortText(report)) == "All saves backed up", "backing up all has a message too");
    report.Failed = 1;
    Check(HasFailed(report) && std::string(GetShortText(report)) == "Not all saves backed up", "also if some failed");
    CloseMenu();
    Check(!g_IsOpen && !g_Config.empty(), "closing the menu saves the settings");
}

// rally is installed, and nx2-layered has it in the place of bay too
static void TestSwapped()
{
    SetFile("/nx2/.layered", "rally 0100000000030000 0 0100000000030000 1 2\n");
    SetFile("/nx2/rally/direct.txt", "0100000000010000 1 Pepper Rally\n");
    SetFile("/kaihen/contents/0100000000030000/exefs/main", "code");
    g_Saves[2].Now = g_Saves[2].Committed = { { "/save", "swapped" } };
    SetSave("installed");
    g_Clock += 3600;
    Open();
    Press(GetGameRow(Rally));
    Press("Back up now");
    const std::vector<Row> rows = GetRows(FindGame(g_Manager, Rally));
    const auto swapped = std::find_if(rows.begin(), rows.end(), [](const Row& row) { return !row.What->Tool.empty(); });
    Check(swapped != rows.end() && swapped->What->Tool == "nx2-layered, slot 2" && FindGame(g_Manager, Rally)->Saves.size() == 2, "both saves of a game are on its page");
    Check(Shows("Nx2-layered, slot 2, ") && Shows("Installed game, "), "and each backup says which one it's from");
    const BackupPlace place = swapped->Place;
    g_Manager.Targets.push_back({ { Rally, "00000000000000010000000000000009" }, "" });
    const std::vector<Target> targets = GetTargets(g_Manager, place, "");
    g_Manager.Targets.pop_back();
    Check(targets.size() == 2 && targets[0].Place.Key == place.Key && targets[1].Tool.empty(), "a backup can go into both of the same user, and first into the one that it's from");

    Press(GetBackupRow(place));
    Press("Restore");
    Check(GetFooter().empty() && GetWindow("Restore this backup?") != nullptr && g_Target == 0 && Shows("Save to replace") && !Shows("This replaces another") && !Shows("Do you start kaiHEN"), "it asks which one");
    PressInDialog("Cancel");
    Check(*g_Saves[0].Committed["/save"] == "installed", "and does nothing yet");
    Press("Restore");
    g_Target = 1;
    Frames(2);
    Check(Shows("This replaces another save of the game: Installed game."), "it says if that isn't the one that the backup is from");
    PressInDialog("Restore");
    Check(*g_Saves[0].Committed["/save"] == "swapped" && *g_Saves[2].Committed["/save"] == "swapped", "the chosen one is replaced");
    g_Saves[2].Now = g_Saves[2].Committed = { { "/save", "changed" } };
    Press(GetBackupRow(place));
    Press("Restore");
    Check(g_Target == 0, "the next time, it's the first one again");
    PressInDialog("Restore");
    Check(*g_Saves[2].Committed["/save"] == "swapped", "so the save goes back to where it's from");

    // which one is incomplete
    g_Saves[2].Now = g_Saves[2].Committed = { { "/save", "changed again" } };
    g_LosesWrites = true;
    Press(GetBackupRow(place));
    Press("Restore");
    PressInDialog("Restore");
    g_LosesWrites = false;
    Check(Shows("Save incomplete (nx2-layered, slot 2), "), "the page says which save is incomplete");
    const auto installed = std::find_if(rows.begin(), rows.end(), [](const Row& row) { return row.What->Tool.empty(); });
    const BackupPlace other = installed->Place;
    Press(GetBackupRow(other));
    Press("Restore");
    Check(g_Target == 1 && Shows("This replaces another save of the game: nx2-layered, slot 2 (incomplete)."), "and that one is replaced, unless another one is chosen");
    PressInDialog("Restore");
    Check(!Shows("Save incomplete"), "then it's fine again");
    bool fits = true;
    for (const char* text : { "nx2-layered, slot 2 (incomplete)", "Switch 2 edition (incomplete)", "nx2-flow, slot 2 (incomplete)", "SeedSwap (incomplete)" })
        fits = fits && ImGui::CalcTextSize("Save to replace").x + Theme::Gap + ImGui::CalcTextSize(text).x + Theme::Detail::ArrowWidth <= DialogWidth;
    Check(fits, "the dialog is wide enough for the name of each save");

    // its save is in another slot now
    SetFile("/nx2/.layered", "rally 0100000000030000 0 0100000000030000 1 3\n");
    Open();
    Press(GetGameRow(Rally));
    Press(GetBackupRow(place));
    Press("Restore");
    Check(GetTargets(g_Manager, place, "").size() == 2 && Shows("Save to replace") && Shows("This replaces another save of the game: "), "it also says that if there are more, but not the one that the backup is from");
    PressInDialog("Cancel");
    SetFile("/nx2/.layered", "rally 0100000000030000 0 0100000000030000 1 2\n");

    g_Program = Bay;
    Frames(20);
    Open();
    const std::vector<ListedGame> games = GetGames(g_Manager);
    Check(g_Manager.Playing == Rally && std::count_if(games.begin(), games.end(), [](const ListedGame& game) { return game.Id == Rally; }) == 1, "the list says which game is really played");
    const std::string list = GetText();
    const size_t name = list.find("Pepper Rally"), playing = list.find("Playing, ");
    Check(playing != std::string::npos && name < playing && playing < list.find("Umberfall") && playing < list.find("Lantern Bay"), "and only that one");
    SetFile("/nx2/rally/direct.txt", "01000000000b0000 1 Cinder Vale\n");
    g_Program = 0;
    g_Settings.BacksUp = false;
    Manager_Set(g_Settings);
    Frames(20);
    g_Program = Bay;
    Frames(20);
    Check(GetGames(g_Manager).back().Id == 0x01000000000b0000 && GetGames(g_Manager).back().Name == "Cinder Vale" && Shows("Cinder Vale"), "also one without backups");
    g_Settings.BacksUp = true;
    Manager_Set(g_Settings);
    SetFile("/nx2/rally/direct.txt", "0100000000010000 1 Pepper Rally\n");
    g_Program = 0;
    Frames(20);
    Open();
    Press(GetGameRow(Rally));
    Press(GetBackupRow(place));
    Press("Restore");
    g_Target = 1;
    RemoveFiles("/nx2");
    RemoveFiles("/kaihen");
    g_Program = Umberfall;
    Frames(20);
    g_Program = 0;
    Frames(20);
    Check(g_Target == 0 && Shows("This replaces another save of the game: Installed game."), "the game can be switched while it asks");
    PressInDialog("Cancel");
    Open();
    Press(GetGameRow(Rally));
    Press(GetBackupRow(place));
    Check(GetTargets(g_Manager, place, "").size() == 1 && GetTargets(g_Manager, place, "")[0].Tool.empty(), "without the tool, only the installed one is left");
    Press("Restore");
    PressInDialog("Cancel");
    g_Saves[2].Now = g_Saves[2].Committed = { { "/save", "b" } };

    // both editions have a save
    AddSave(0x0400000000010000, 1, { { "/save", "new edition" } });
    g_Clock += 3600;
    Open();
    Press(GetGameRow(Rally));
    Press("Back up now");
    Check(Shows("Switch 1 edition, ") && Shows("Switch 2 edition, "), "backups of both editions say which one they are from");
    g_Saves.pop_back();

    static constexpr u64 basic = 0x0100C9100B06A000;
    AddSave(basic, 1, { { "/save", "kaihen" } });
    Open();
    Press("Back up all");
    Press(GetGameRow(basic));
    Press(GetBackupRow(GetRows(FindGame(g_Manager, basic))[0].Place));
    Press("Restore");
    Check(Shows("Do you start kaiHEN with the save of this game?"), "it warns before it replaces a save that can start kaihen");
    PressInDialog("Cancel");
    g_Saves.pop_back();
}

// seedswap has another game in the place of rally, and swaps only the save of its first user
static void TestReplaced()
{
    AddSave(Rally, 2, { { "/save", "other user" } });
    SetSave("replaced");
    const u8* bytes = (const u8*)&g_Saves[0].Info.uid;
    std::string user;
    char text[4];
    for (size_t i = 0; i < sizeof(AccountUid); i++)
    {
        snprintf(text, sizeof(text), "%02x", bytes[i]);
        user += text;
    }
    SetFile("/config/seedswap/config.ini", "play_user=" + user + "\n");
    SetFile("/switch/seedswap/state.ini", "active.0100000000010000=01000000000a0000\nhost=0100000000010000\n");
    SetFile("/switch/seedswap/games/01000000000a0000/game.ini", "name=Moss Harbor\ntitle_id=01000000000A0000\n");
    SetFile("/kaihen/contents/0100000000010000/exefs.nsp", "code");
    SetFile("/kaihen/contents/0100000000010000/romfs.bin", "files");
    g_Clock += 3600;
    Open();
    Press(GetGameRow(Rally));
    Check(Shows("In its place now: Moss Harbor"), "the page says which game is in its place");
    const BackupPlace own = GetPlace(0);
    Press(GetBackupRow(own));
    Press("Restore");
    Check(GetWindow("Restore this backup?") == nullptr && Shows("In its place now: Moss Harbor"), "its backups can't be restored then, and it says why");
    g_Program = Rally;
    Frames(20);
    Check(Shows("In its place now: Moss Harbor") && !Shows("Close the game"), "also while the other game runs");
    g_Program = 0;
    g_Settings.BacksUp = false;
    Manager_Set(g_Settings);
    Frames(20);
    g_Settings.BacksUp = true;
    Manager_Set(g_Settings);
    const auto make_closed = [](u64 id)
    {
        CloseMenu();
        g_Message.clear();
        Manager_Make(id);
        Frames(4);
    };
    Open();
    Press("Back up all");
    Check(GetFooter() == "1 save backed up.\nOther games are in place of some saves.", "backing up all says that some were left out");
    Press("Back up all");
    Check(GetFooter() == "Nothing new to back up.\nOther games are in place of some saves.", "also if there's nothing new");
    g_Settings.SetLeftOut(Rally, true);
    Manager_Set(g_Settings);
    Press("Back up all");
    Check(GetFooter() == "Nothing new to back up.", "but not if it isn't wanted anyway");
    g_Settings.SetLeftOut(Rally, false);
    Manager_Set(g_Settings);
    g_Saves.back().Now = g_Saves.back().Committed = { { "/save", "other user again" } };
    g_Clock += 3600;
    Press(GetGameRow(Rally));
    Press("Back up now");
    Check(GetFooter() == "Another game is in its place now.\nSwitch to this one first.", "the save of the other user isn't backed up either, as the game can have written into it");
    const Report partial = { .Type = Task_Make, .Result = Outcome_Done, .Id = Rally, .Game = "Pepper Rally", .Replaced = 1 };
    g_Manager.Last = partial;
    Check(GetFooter() == "Only some saves could be backed up.\nSwitch to this game first for the rest.", "it says if only some saves were skipped");
    g_Page = Page_Games;
    Check(GetFooter() == "Not all saves backed up\nPepper Rally", "and in the list of games, after going back before it was done");
    ShowReport(partial);
    Check(g_Message == "Not all saves backed up, Pepper Rally" && g_MessageType == OverlayNotification_Warning, "or in a notification, if the menu was closed");
    make_closed(Rally);
    Check(g_Message == "Another game is in its place, Pepper Rally" && g_MessageType == OverlayNotification_Warning, "if the menu was closed, a notification says why, and not as an error");
    Open();
    Press(GetGameRow(Rally));
    for (const char* folder : { "/switch/seedswap", "/config/seedswap", "/kaihen" })
        RemoveFiles(folder);
    Press("Back up now");
    Check(GetFooter() == "Save backed up.", "once it's switched back, none is skipped");
    static constexpr u64 hidden = 0x01000000000a0000;
    make_closed(hidden);
    Check(g_Message == "This game isn't in place, Moss Harbor" && g_MessageType == OverlayNotification_Warning, "and the notification about the other game has its name");
    Open();
    Press(GetGameRow(Rally));
    Check(!Shows("In its place now") && Shows("Choose a backup to restore it."), "and the page doesn't mention it anymore");
    Press("Back");
    Press(GetGameRow(hidden));
    Check(Shows("This game isn't in place now."), "the other game isn't in place then");
    const BackupPlace other = GetRows(FindGame(g_Manager, hidden))[0].Place;
    Press(GetBackupRow(other));
    Press("Restore");
    Check(GetWindow("Restore this backup?") == nullptr && Shows("This game isn't in place now."), "so it can't be restored");
    g_Manager.IsClear = false;
    Press("Restore");
    Check(GetWindow("Restore this backup?") != nullptr, "but if that isn't sure, it can be tried");
    PressInDialog("Cancel");
    Manager_Delete(other);
    Frames(4);
    g_Saves.pop_back();
}

int main()
{
    g_Sd.Now["/config"] = std::nullopt;
    AddSave(Rally, 1, { { "/save", "first" } });
    AddSave(Umberfall, 1, { { "/save", "a" } });
    AddSave(Bay, 1, { { "/save", "b" } });
    Ui_Init();
    g_Save.Load<4096>(g_Settings);
    Manager_Set(g_Settings);
    g_ShowReport = ShowReport;
    TestTexts();
    TestPages();
    TestRestore();
    TestBackup();
    TestNames();
    TestGames();
    TestSettings();
    TestIncomplete();
    TestMessages();
    TestSwapped();
    TestReplaced();
    TestClosed();
    TestWidths();
    TestSearch();
    TestWrongSettings();
    return CheckResult();
}
