// finds values in the memory of the game, changes and freezes them, and runs cheat codes

#include "cheats.h"
#include "clock.h"
#include "code_list.h"
#include "install.h"
#include "list_search.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdio.h>
#include <string.h>

static constexpr float Width = 548, MaxHeight = 692, PadWidth = 284, EnterWidth = 350, ButtonWidth = 96, FreezeWidth = 80, CodeHeight = Theme::Settings::Height, AddressWidth = 100, ValuePadding = 8, ValueSpace = 2;
static constexpr float ShownMatches = 3.5f, ShownEdits = 2.5f, ShownEditsInMemory = 1.5f; // half of one shows that there are more
static constexpr float SaveAndLoadWidth = 280, ShownCodes = 9.5f;
static constexpr int ViewRows = 8;
static constexpr u64 ViewMargin = (CheatViewSize - ViewRows * 16) / 2; // or the page is empty for a moment after going up or down
// from the left
static constexpr float FreezeX = Width - FreezeWidth, RemoveX = FreezeX - Theme::Gap - ButtonWidth, ChangeX = RemoveX - Theme::Gap - ButtonWidth;

static constexpr struct { CheatType Type; const char* Name; } Types[] =
{
    { CheatType_Int,   "32-bit integer" },
    { CheatType_Float, "32-bit float" },
    { CheatType_Short, "16-bit unsigned" },
    { CheatType_Byte,  "8-bit unsigned" },
};

// the button of the controller that does the same, and its icon. not zl, zr and -, they close the menu
struct Shortcut { ImGuiKey Key; ImWchar Icon; };
static constexpr Shortcut ShortcutX = { ImGuiKey_GamepadFaceUp, 0xE0E2 }, ShortcutY = { ImGuiKey_GamepadFaceLeft, 0xE0E3 };
static constexpr Shortcut ShortcutL = { ImGuiKey_GamepadL1, 0xE0E4 }, ShortcutR = { ImGuiKey_GamepadR1, 0xE0E5 }, ShortcutPlus = { ImGuiKey_GamepadStart, 0xE0EF };

static struct
{
    int  Type; // in the list above
    bool HasTab, ShowsCodes;
    bool HasMatches;
    u64  InstalledFor; // the program id it was checked for
    u64  MadeModFor;
    u64  InstallDrawnAt;
    InstallState Install;
    bool WasRemoved, HasError;
    int  RemovedCount;
    u64  CodesDrawnAt;
    bool HasTooManyCodes, HasSaveFailed;
    ListSearch CodeSearch;
    int  NextEdit; // gets the focus of one that was removed. counts from 1
    // the page with the memory around a value
    u64  Viewed; // its address, 0 while the page is closed
    int  ViewType; // in the list above
    u64  Page; // the first address that is shown
    bool GoToViewed, HadPopup;
    u64  LastViewed; // the one that opened the page. gets the focus again
} g_Menu;

// for a search, or to change a value
static struct
{
    bool      Open;
    bool      IsNew; // the first key replaces the text
    u32       Value; // until then. the text can be rounded
    char      Text[16];
    CheatType Type;
    int       Edit; // -1 for a search
    u64       Address;
    bool      Freeze;
} g_Pad;

static bool ShortcutButton(const char* label, ImVec2 size, Shortcut shortcut, ImGuiInputFlags flags = 0)
{
    ImGui::SetNextItemShortcut(shortcut.Key, flags);
    return Theme::IconButton(label, size.x, shortcut.Icon, size.y);
}

static bool MainShortcutButton(const char* label, ImVec2 size, Shortcut shortcut)
{
    ImGui::SetNextItemShortcut(shortcut.Key);
    return Theme::MainButton(label, size, shortcut.Icon);
}

static void ShortcutSwitch(const char* name, bool* value, float width, Shortcut shortcut)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::SetNextItemShortcut(shortcut.Key);
    Theme::Settings(width).Switch(name, value);
    if (Theme::HasButtonIcon(shortcut.Icon))
        Theme::DrawButtonIcon(ImGui::GetWindowDrawList(), ImVec2(pos.x + ImGui::CalcTextSize(name).x + Theme::Gap + ImGui::GetFontSize() / 2, pos.y + Theme::Settings::Height / 2 + 2), shortcut.Icon, Theme::DimColor); // letters are a bit below the middle
}

static void OpenSearchPad()
{
    g_Pad = {};
    g_Pad.Open = true;
    g_Pad.Type = Types[g_Menu.Type].Type;
    g_Pad.Edit = -1;
}

static void OpenEditPad(int edit, u64 address, CheatType type, u32 value, bool freeze)
{
    g_Pad = {};
    g_Pad.Open = g_Pad.IsNew = true;
    g_Pad.Value = value;
    g_Pad.Type = type;
    g_Pad.Edit = edit;
    g_Pad.Address = address;
    g_Pad.Freeze = freeze;
    Cheats_FormatValue(type, value, g_Pad.Text, sizeof(g_Pad.Text));
}

static void PressKey(char key)
{
    if (g_Pad.IsNew)
        g_Pad.Text[0] = 0;
    g_Pad.IsNew = false;
    const size_t length = strlen(g_Pad.Text);
    if (length == sizeof(g_Pad.Text) - 1)
        return;
    g_Pad.Text[length] = key;
    g_Pad.Text[length + 1] = 0;
}

static void DeleteKey()
{
    const size_t length = strlen(g_Pad.Text);
    if (length > 0)
        g_Pad.Text[g_Pad.IsNew ? 0 : length - 1] = 0;
    g_Pad.IsNew = false;
}

// 16 bytes are too many for a line
static u32 GetViewRowSize() { return Types[g_Menu.ViewType].Type == CheatType_Byte ? 8 : 16; }

static void GoToPage(Cheats& cheats, u64 address)
{
    g_Menu.Page = address;
    cheats.Command.ViewAddress = address - ViewMargin;
    Cheats_Send();
}

static void ViewMemory(Cheats& cheats, u64 address, CheatType type)
{
    if (g_Menu.Viewed == 0)
        g_Menu.LastViewed = address;
    g_Menu.Viewed = address;
    g_Menu.ViewType = (int)(std::find_if(std::begin(Types), std::end(Types), [=](const auto& t) { return t.Type == type; }) - Types);
    g_Menu.GoToViewed = true;
    GoToPage(cheats, address / CheatViewPart * CheatViewPart - ViewRows / 2 * GetViewRowSize());
}

// text fields don't work in overlays
static bool DrawPad(Cheats& cheats, u32* out)
{
    if (g_Pad.Open)
        ImGui::OpenPopup("pad");
    g_Pad.Open = false;
    // next to the window
    const ImVec2 pos = ImGui::GetWindowPos();
    const float right = pos.x + ImGui::GetWindowWidth() + Theme::Gap, screen = ImGui::GetIO().DisplaySize.x;
    ImGui::SetNextWindowPos(ImVec2(right + PadWidth < screen ? right : screen - PadWidth, pos.y), ImGuiCond_Appearing);
    // or the first text has a line for each letter in the first picture, and the pad gets too high
    ImGui::SetNextWindowContentSize(ImVec2(PadWidth - 2 * ImGui::GetStyle().WindowPadding.x, 0));
    if (!ImGui::BeginPopup("pad"))
        return false;

    bool done = false;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const ImVec2 key_size(76, 52), wide((key_size.x * 3 + gap) / 2, 52);
    const float width = key_size.x * 3 + 2 * gap;
    Theme::AlignFirstText();
    char hint[40] = "New value";
    if (g_Pad.Edit < 0)
        strcpy(hint, "Value");
    else if (g_Menu.Viewed != 0)
        snprintf(hint, sizeof(hint), "New value at %lX", (unsigned long)g_Pad.Address); // only the lines have one there
    Theme::SmallHint(hint);
    ImGui::PushFont(nullptr, 30.0f);
    if (g_Pad.IsNew)
        ImGui::TextDisabled("%s", g_Pad.Text);
    else
        ImGui::Text("%s_", g_Pad.Text);
    ImGui::PopFont();

    static constexpr char keys[][2] = { "7", "8", "9", "4", "5", "6", "1", "2", "3", "-", "0", "." };
    for (int i = 0; i < IM_COUNTOF(keys); i++)
    {
        if (i % 3 != 0)
            ImGui::SameLine();
        ImGui::BeginDisabled((keys[i][0] == '.' && g_Pad.Type != CheatType_Float) || (keys[i][0] == '-' && g_Pad.Type < CheatType_Int));
        if (ImGui::Button(keys[i], key_size))
            PressKey(keys[i][0]);
        ImGui::EndDisabled();
        if (i == 4 && ImGui::IsWindowAppearing())
            ImGui::SetItemDefaultFocus();
    }
    if (g_Pad.Edit >= 0)
        ShortcutSwitch("Freeze", &g_Pad.Freeze, width, ShortcutL);
    if (ShortcutButton("Delete", wide, ShortcutY, ImGuiInputFlags_Repeat))
        DeleteKey();
    ImGui::SameLine();
    // after all keys, or the message below flashes up
    *out = g_Pad.Value;
    const bool is_valid = g_Pad.IsNew || Cheats_ParseValue(g_Pad.Type, g_Pad.Text, out);
    ImGui::BeginDisabled(!is_valid);
    if (MainShortcutButton(g_Pad.Edit < 0 ? "Search" : "Change", wide, ShortcutPlus))
    {
        done = true;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    if (g_Pad.Edit >= 0 && ShortcutButton("View memory", ImVec2(width, Theme::ControlHeight), ShortcutX))
    {
        ViewMemory(cheats, g_Pad.Address, g_Pad.Type);
        ImGui::CloseCurrentPopup();
    }
    if (!is_valid && g_Pad.Text[0] != 0 && strcmp(g_Pad.Text, "-") != 0)
    {
        ImGui::PushFont(nullptr, Theme::SmallText);
        ImGui::TextColored(ImColor(Theme::ErrorColor), "Invalid for this type");
        ImGui::PopFont();
    }
    ImGui::EndPopup();
    return done;
}

static void DrawError()
{
    if (g_Menu.HasError)
        ImGui::TextColored(ImColor(Theme::ErrorColor), "Failed, see /logs/nx2-imgui-cheats.log");
}

static void DrawNoGame()
{
    ImGui::Text("No game is running");
    Theme::SmallHint("Start a Switch 2 game to use cheats.");
    Theme::Separator();
    Theme::SmallHint("The cheat helper is an exefs module. Remove it if a game doesn't start, or before you delete this plugin.");
    if (ImGui::Button("Remove from all games", ImVec2(Width, Theme::ControlHeight)))
    {
        g_Menu.RemovedCount = Install_RemoveAll(CheatHelper);
        g_Menu.HasError = g_Menu.RemovedCount < 0;
        g_Menu.WasRemoved = !g_Menu.HasError;
    }
    if (g_Menu.WasRemoved && g_Menu.RemovedCount == 0)
        ImGui::TextDisabled("The helper isn't installed in any game");
    else if (g_Menu.WasRemoved)
        ImGui::TextColored(ImColor(Theme::GoodColor), g_Menu.RemovedCount == 1 ? "Removed from 1 game" : "Removed from %d games", g_Menu.RemovedCount);
    DrawError();
}

static void DrawInstall(const Cheats& cheats)
{
    // the mod plugin can change it while this menu is closed
    const u64 now = NowNs();
    if (g_Menu.InstalledFor != cheats.ProgramId || now > g_Menu.InstallDrawnAt + 1000000000)
    {
        g_Menu.InstalledFor = cheats.ProgramId;
        g_Menu.Install = Install_GetState(cheats.ProgramId, CheatHelper);
    }
    g_Menu.InstallDrawnAt = now;
    if (g_Menu.Install == Install_Added)
    {
        ImGui::TextColored(ImColor(Theme::GoodColor), "Restart the game");
        Theme::SmallHint("The cheat helper is loaded when the game starts.");
        return;
    }
    const char* text = "The cheat helper isn't installed in this game";
    const char* hint = "It's an exefs module that reads and writes the game's memory. Don't play online with it.";
    const char* button = "Install";
    if (g_Menu.Install == Install_Off)
    {
        text = "The cheat helper is disabled in this game";
        hint = "It was turned off in the mod plugin, or another mod uses its file. Don't play online with it.";
        button = "Enable";
    }
    else if (cheats.State == CheatsState_OldHelper)
    {
        text = "The cheat helper in this game has another version";
        hint = "It has to match this plugin. Don't play online with it.";
        button = "Replace";
    }
    ImGui::Text("%s", text);
    Theme::SmallHint(hint);
    if (Theme::MainButton(button, ImVec2(Width, Theme::ControlHeight)))
    {
        g_Menu.HasError = !Install_Add(cheats.ProgramId, CheatHelper);
        if (!g_Menu.HasError)
            g_Menu.Install = Install_Added;
    }
    DrawError();
}

static void StartSearch(Cheats& cheats, CheatSearch search, u32 value)
{
    cheats.Command.Search = search;
    cheats.Command.Type = Types[g_Menu.Type].Type;
    cheats.Command.Value = value;
    cheats.Command.SearchId++;
    g_Menu.HasMatches = true;
    Cheats_Send();
}

static bool DrawTypes(int* type, float width)
{
    return Theme::Settings(width).Choice("Type", type, IM_COUNTOF(Types), [](int i) { return Types[i].Name; });
}

static void DrawNewSearch()
{
    Theme::SmallHint("Save your game first, a search can crash it in rare cases.");
    DrawTypes(&g_Menu.Type, Width);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Theme::Gap / 2);
    if (MainShortcutButton("Enter value", ImVec2(Width, Theme::ControlHeight), ShortcutX))
        OpenSearchPad();
}

// the one that has this address already, or an empty one, or -1
static int FindEdit(const CheatCommand& command, u64 address)
{
    int empty = -1;
    for (int i = 0; i < CheatEditCount; i++)
    {
        if (command.Edits[i].Address == address)
            return i;
        if (empty < 0 && command.Edits[i].Address == 0)
            empty = i;
    }
    return empty;
}

// a value that was changed isn't as bright as what has the highlight or the main button
static bool ListItem(const char* label, ImVec2 size, bool is_changed)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    if (is_changed)
        ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), Theme::HighlightColor, Theme::ControlRadius);
    return Theme::ListItem(label, size, false);
}

static bool ListRow(const char* label, ImVec2 size, bool is_changed = false)
{
    if (ImGui::IsRectVisible(size))
        Theme::DrawLine(ImGui::GetCursorScreenPos(), size.x);
    return ListItem(label, size, is_changed);
}

static void DrawMatch(const Cheats& cheats, int index, float width)
{
    const CheatCommand& command = cheats.Command;
    const CheatMatch& match = cheats.Status.Shown[index];
    const int edit = FindEdit(command, match.Address);
    const bool is_changed = edit >= 0 && command.Edits[edit].Address != 0;
    // the helper may not have written it yet
    const u32 current = is_changed && command.Edits[edit].Type == command.Type ? Cheats_GetValue(edit) : match.Value;
    char value[16], address[24], label[16];
    Cheats_FormatValue(command.Type, current, value, sizeof(value));
    snprintf(address, sizeof(address), "%lX", (unsigned long)match.Address);
    snprintf(label, sizeof(label), "###%d", index);

    const ImVec2 pos = ImGui::GetCursorScreenPos();
    // not disabled, or the list can't be dragged by it
    if (ListRow(label, ImVec2(width, Theme::ListButtonHeight), is_changed) && edit >= 0)
        OpenEditPad(edit, match.Address, command.Type, current, is_changed && command.Edits[edit].Frozen);
    if (match.Address == g_Menu.LastViewed)
        ImGui::FocusItem();

    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddText(ImVec2(pos.x + Theme::Gap, pos.y + (Theme::ListButtonHeight - ImGui::GetFontSize()) / 2), edit < 0 ? Theme::DimColor : is_changed ? Theme::AccentColor : IM_COL32_WHITE, value);
    ImGui::PushFont(nullptr, Theme::SmallText);
    list->AddText(ImVec2(pos.x + width - ImGui::CalcTextSize(address).x - Theme::Gap, pos.y + (Theme::ListButtonHeight - Theme::SmallText) / 2), Theme::DimColor, address);
    ImGui::PopFont();
}

static void DrawMatches(const Cheats& cheats)
{
    const int count = cheats.Status.KeptCount;
    const float width = Width - Theme::GetScrollbarSpace(count, ShownMatches);
    const float start = ImGui::GetCursorPosX();
    ImGui::SetCursorPosX(start + Theme::Gap);
    ImGui::Text(count == 1 ? "1 result" : "%d results", count);
    ImGui::SameLine(start + width - Theme::Gap - ImGui::CalcTextSize("Address").x);
    ImGui::TextColored(ImColor(Theme::DimColor), "Address");
    ImGui::BeginChild("matches", ImVec2(Width, std::min((float)count, ShownMatches) * Theme::ListButtonHeight), ImGuiChildFlags_NavFlattened);
    Theme::DrawListTop(width);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    for (int i = 0; i < count; i++)
        DrawMatch(cheats, i, width);
    ImGui::PopStyleVar();
    ImGui::EndChild();
}

static void DrawResults(Cheats& cheats)
{
    const CheatStatus& status = cheats.Status;
    if (Cheats_IsSearching())
    {
        char text[32];
        snprintf(text, sizeof(text), "Searching, %u MB", status.SearchedMb);
        ImGui::ProgressBar(-(float)ImGui::GetTime(), ImVec2(Width, Theme::ControlHeight), text);
        Theme::SmallHint("The search pauses while the game is suspended.");
        if (ShortcutButton("New search", ImVec2(Width, Theme::ControlHeight), ShortcutY))
            g_Menu.HasMatches = false;
        // what started it can be pressed again afterwards. and pressing it twice must not start over
        Theme::KeepFocus();
        return;
    }
    if (status.MatchCount == 0)
    {
        ImGui::Text("No results");
        Theme::SmallHint("Start a new search, or try another type.");
    }
    else if (status.KeptCount <= CheatShownCount)
        DrawMatches(cheats);
    else
    {
        ImGui::Text("%u results", status.MatchCount);
        Theme::SmallHint("Change the value in the game, then enter the new one.");
        if (status.MatchCount > status.KeptCount)
            Theme::SmallHint("There were too many to keep all of them. If yours is missing later, search for a less common value.");
    }

    if (status.MatchCount > 0)
    {
        if (MainShortcutButton("Enter new value", ImVec2(EnterWidth, Theme::ControlHeight), ShortcutX))
            OpenSearchPad();
        ImGui::SameLine();
    }
    if (ShortcutButton("New search", ImVec2(status.MatchCount > 0 ? Width - Theme::Gap - EnterWidth : Width, Theme::ControlHeight), ShortcutY))
        g_Menu.HasMatches = false;
    if (status.MatchCount == 0)
        return;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + Theme::Gap);
    Theme::SmallHint("Filter by change");
    // the same space around each text
    static constexpr float up_width = 160, down_width = 160, changed_width = 112, same_width = Width - 3 * Theme::Gap - up_width - down_width - changed_width;
    if (ShortcutButton("Increased", ImVec2(up_width, Theme::ControlHeight), ShortcutL))
        StartSearch(cheats, CheatSearch_Increased, 0);
    ImGui::SameLine();
    if (ShortcutButton("Decreased", ImVec2(down_width, Theme::ControlHeight), ShortcutR))
        StartSearch(cheats, CheatSearch_Decreased, 0);
    ImGui::SameLine();
    if (ImGui::Button("Changed", ImVec2(changed_width, Theme::ControlHeight)))
        StartSearch(cheats, CheatSearch_Changed, 0);
    ImGui::SameLine();
    if (ImGui::Button("Same", ImVec2(same_width, Theme::ControlHeight)))
        StartSearch(cheats, CheatSearch_Unchanged, 0);
}

static void DrawEdit(CheatEdit& edit, int index, float width, int next)
{
    ImGui::PushID(index);
    const ImVec2 start = ImGui::GetCursorPos();
    const float offset = width - Width, y = start.y + (Theme::RowHeight - Theme::ControlHeight) / 2;
    const u32 current = Cheats_GetValue(index);
    char value[16], address[24];
    Cheats_FormatValue(edit.Type, current, value, sizeof(value));
    snprintf(address, sizeof(address), "%lX", (unsigned long)edit.Address);
    Theme::DrawRowText(ImGui::GetCursorScreenPos(), width, Theme::Gap, ChangeX + offset - Theme::Gap, Theme::DimColor, value, address);
    Theme::DragArea(ChangeX + offset - Theme::Gap);

    ImGui::SetCursorPos(ImVec2(start.x + ChangeX + offset, y));
    if (Theme::ListButton("Change", ImVec2(ButtonWidth, Theme::ControlHeight)))
        OpenEditPad(index, edit.Address, edit.Type, current, edit.Frozen);
    ImGui::SetCursorPos(ImVec2(start.x + RemoveX + offset, y));
    if (Theme::ListButton("Remove", ImVec2(ButtonWidth, Theme::ControlHeight)))
    {
        edit.Address = 0;
        g_Menu.NextEdit = next + 1;
        Cheats_Send();
    }
    else if (g_Menu.NextEdit == index + 1)
    {
        ImGui::FocusItem();
        g_Menu.NextEdit = 0;
    }
    ImGui::SetCursorPos(ImVec2(start.x + FreezeX + offset, y));
    Theme::Switch("##freeze", FreezeWidth, edit.Frozen, [&]
    {
        edit.Value = current;
        edit.Frozen = !edit.Frozen;
        Cheats_Send();
    });
    Theme::EndRow(start);
    ImGui::PopID();
}

static void DrawEdits(Cheats& cheats, float shown)
{
    CheatEdit* edits = cheats.Command.Edits;
    const int count = (int)std::count_if(edits, edits + CheatEditCount, [](const CheatEdit& edit) { return edit.Address != 0; });
    if (count == 0)
        return;
    const float width = Width - Theme::GetScrollbarSpace(count, shown), start = ImGui::GetCursorPosX();
    ImGui::Spacing();
    ImGui::SetCursorPosX(start + Theme::Gap);
    ImGui::Text("Edited values");
    ImGui::SameLine(start + FreezeX + width - Width + (FreezeWidth - ImGui::CalcTextSize("Freeze").x) / 2);
    ImGui::TextColored(ImColor(Theme::DimColor), "Freeze");
    Theme::BeginList("cheats", Width, count, shown);
    for (int i = 0, last = -1; i < CheatEditCount; i++)
    {
        if (edits[i].Address == 0)
            continue;
        const CheatEdit* next = std::find_if(edits + i + 1, edits + CheatEditCount, [](const CheatEdit& edit) { return edit.Address != 0; });
        DrawEdit(edits[i], i, width, next != edits + CheatEditCount ? next - edits : last);
        last = i;
    }
    Theme::EndList();
    if (count == CheatEditCount)
        Theme::SmallHint("All slots in use. Remove an edited value to free a slot.");
}

static void DrawValue(const Cheats& cheats, int index, ImVec2 size)
{
    const CheatView& view = cheats.View;
    const CheatType type = Types[g_Menu.ViewType].Type;
    const u32 type_size = GetTypeSize(type);
    const u64 address = g_Menu.Page + index * type_size, offset = address - view.Address;
    const bool is_known = offset < CheatViewSize && (view.Readable >> offset / CheatViewPart & 1) != 0;
    const int edit = FindEdit(cheats.Command, address);
    const bool is_changed = edit >= 0 && cheats.Command.Edits[edit].Address != 0;
    u32 value = 0;
    if (is_known)
        memcpy(&value, &view.Bytes[offset], type_size);
    if (is_changed && cheats.Command.Edits[edit].Type == type)
        value = Cheats_GetValue(edit);

    const ImVec2 pos = ImGui::GetCursorScreenPos(), end(pos.x + size.x, pos.y + size.y);
    const bool is_viewed = g_Menu.Viewed - address < type_size;
    if (is_viewed)
        ImGui::GetWindowDrawList()->AddRectFilled(pos, end, Theme::ButtonColor, ImGui::GetStyle().FrameRounding);
    ImGui::PushID(index);
    // not disabled, or a controller can't get past it
    if (ListItem("##value", size, is_changed) && is_known && edit >= 0)
        OpenEditPad(edit, address, type, value, is_changed && cheats.Command.Edits[edit].Frozen);
    ImGui::PopID();
    if (is_viewed && g_Menu.GoToViewed)
    {
        ImGui::GetCurrentContext()->NavId = 0; // or a button in the list below keeps it
        ImGui::FocusItem();
        ImGui::SetScrollY(0);
        g_Menu.GoToViewed = false;
    }
    if (!is_known)
        return;
    // the others would be hard to find between zeros and what isn't a decimal number
    const bool is_likely = type == CheatType_Float ? std::isnormal(std::bit_cast<float>(value)) : value != 0;
    char text[16];
    Cheats_FormatValue(type, value, text, sizeof(text));
    ImGui::PushFont(nullptr, Theme::SmallText);
    ImGui::PushStyleColor(ImGuiCol_Text, is_changed ? Theme::AccentColor : edit < 0 || !is_likely ? Theme::DimColor : IM_COL32_WHITE);
    if (ImGui::CalcTextSize(text).x > size.x - 2 * ValuePadding)
        Cheats_FormatValue(type, value, text, sizeof(text), 4);
    // level with the address
    ImGui::RenderTextClipped(ImVec2(pos.x, pos.y - ValueSpace), ImVec2(end.x - ValuePadding, end.y), text, nullptr, nullptr, ImVec2(1, 0.5f));
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

static void DrawValues(Cheats& cheats)
{
    const s64 last_size = GetViewRowSize();
    const ImVec2 top = ImGui::GetCursorPos();
    static constexpr float buttons_x = Width - 2 * ButtonWidth - Theme::Gap;
    if (DrawTypes(&g_Menu.ViewType, buttons_x - 2 * Theme::Gap))
        GoToPage(cheats, g_Menu.Page + ViewRows / 2 * (last_size - GetViewRowSize())); // the middle stays there
    const u32 row_size = GetViewRowSize();
    ImGui::SetCursorPos(ImVec2(top.x + buttons_x, top.y + (Theme::Settings::Height - Theme::ControlHeight) / 2));
    if (ShortcutButton("Up", ImVec2(ButtonWidth, Theme::ControlHeight), ShortcutL, ImGuiInputFlags_Repeat))
        GoToPage(cheats, g_Menu.Page - ViewRows * row_size);
    ImGui::SameLine();
    if (ShortcutButton("Down", ImVec2(ButtonWidth, Theme::ControlHeight), ShortcutR, ImGuiInputFlags_Repeat))
        GoToPage(cheats, g_Menu.Page + ViewRows * row_size);
    const int columns = row_size / GetTypeSize(Types[g_Menu.ViewType].Type);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    const float start = ImGui::GetCursorPosX();
    for (int i = 0; i < ViewRows; i++)
    {
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        char address[24];
        snprintf(address, sizeof(address), "%lX", (unsigned long)(g_Menu.Page + i * row_size));
        Theme::DrawLine(pos, Width);
        ImGui::GetWindowDrawList()->AddText(nullptr, Theme::SmallText, ImVec2(pos.x, pos.y + (Theme::ListButtonHeight - Theme::SmallText) / 2), Theme::DimColor, address);
        // next to each other, those that were changed would look like one
        ImGui::SetCursorPos(ImVec2(start + AddressWidth + ValueSpace, ImGui::GetCursorPosY() + ValueSpace));
        for (int j = 0; j < columns; j++)
        {
            if (j > 0)
                ImGui::SameLine(0, ValueSpace);
            DrawValue(cheats, i * columns + j, ImVec2((Width - AddressWidth) / columns - ValueSpace, Theme::ListButtonHeight - ValueSpace));
        }
    }
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0, 0)); // the space below it
}

static void DrawMemory(Cheats& cheats)
{
    char text[40];
    snprintf(text, sizeof(text), "Around %lX", (unsigned long)g_Menu.Viewed);
    const bool goes_back = Theme::DrawPage(Width, ButtonWidth, Theme::DimColor, "Memory", text, "Back", [&] { DrawValues(cheats); });
    // b also closes these, and that already happened
    const bool had_popup = g_Menu.HadPopup;
    g_Menu.HadPopup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
    if (!goes_back || had_popup)
        return;
    g_Menu.Viewed = cheats.Command.ViewAddress = 0;
    Cheats_Send();
}

static void DrawCode(const ListedCheat& cheat, size_t index, float width)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::PushID((int)index);
    // not disabled, or the list can't be dragged by it
    if (ListRow("##code", ImVec2(width, CodeHeight)) && cheat.IsValid)
        g_Menu.HasTooManyCodes = !CodeList_SetOn(index, !cheat.IsOn);
    ImGui::PopID();
    // some files have so many that the picture would get too large
    if (!ImGui::IsItemVisible())
        return;

    static constexpr char mistake[] = "Invalid code";
    ImGui::PushFont(nullptr, Theme::SmallText);
    const float control_width = cheat.IsValid ? Theme::SwitchSize.x : ImGui::CalcTextSize(mistake).x;
    ImGui::PopFont();
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float center = pos.y + CodeHeight / 2, control = pos.x + width - Theme::Gap - control_width;
    ImGui::PushStyleColor(ImGuiCol_Text, cheat.IsValid ? IM_COL32_WHITE : Theme::DimColor);
    ImGui::RenderTextEllipsis(list, ImVec2(pos.x + Theme::Gap, center - ImGui::GetFontSize() / 2), ImVec2(control - Theme::Gap, pos.y + CodeHeight), control - Theme::Gap, cheat.Name.c_str(), cheat.Name.c_str() + cheat.Name.size(), nullptr);
    ImGui::PopStyleColor();
    if (!cheat.IsValid)
        return list->AddText(nullptr, Theme::SmallText, ImVec2(control, center - Theme::SmallText / 2), Theme::DimColor, mistake);
    Theme::DrawSwitch(ImVec2(control + Theme::SwitchSize.x / 2, center), cheat.IsOn);
}

static void DrawSaveAndLoad(const CodeList& codes, float width)
{
    const ImVec2 size((width - Theme::Gap) / 2, Theme::ControlHeight);
    const bool are_any_on = std::any_of(codes.Cheats.begin(), codes.Cheats.end(), [](const ListedCheat& cheat) { return cheat.IsOn; });
    ImGui::BeginDisabled(!are_any_on || codes.IsSaved);
    if (ImGui::Button("Save", size))
        g_Menu.HasSaveFailed = !CodeList_Save();
    ImGui::EndDisabled();
    ImGui::SameLine();
    char label[32] = "Load###load";
    if (!codes.Saved.empty())
        snprintf(label, sizeof(label), "Load (%d)###load", (int)codes.Saved.size());
    ImGui::BeginDisabled(codes.Saved.empty() || codes.IsSaved);
    if (ImGui::Button(label, size))
        g_Menu.HasTooManyCodes = !CodeList_Load();
    ImGui::EndDisabled();
}

static void DrawCodes(const Cheats& cheats)
{
    const CodeList& codes = CodeList_Get();
    if (codes.HasError)
    {
        ImGui::TextColored(ImColor(Theme::ErrorColor), "Can't read the cheat file, see /logs/nx2-imgui-cheats.log");
        return;
    }
    // the others need a master code, there's nothing to choose
    std::vector<size_t> shown;
    for (size_t i = 0; i < codes.Cheats.size(); i++)
        if (!codes.Cheats[i].IsMaster || !codes.Cheats[i].IsValid)
            shown.push_back(i);
    if (shown.empty())
    {
        if (codes.Path.empty())
            return Theme::SmallHint("Can't read the build ID of this game, so its cheat file can't be found.");
        // the path is longer than a line
        const size_t name = codes.Path.rfind('/') + 1;
        const std::string text = codes.HasFile ? "No cheat codes in\n" : "No cheat file for this build ID. Expected at\n";
        Theme::SmallHint((text + codes.Path.substr(0, name) + "\n" + codes.Path.substr(name)).c_str());
        return;
    }
    const size_t count = shown.size();
    const bool has_search = count > SearchedRows;
    bool shows_list = false;
    if (has_search)
    {
        ImGui::BeginGroup(); // or SameLine() continues before the cross
        shows_list = ListSearch_Draw(g_Menu.CodeSearch, "Search", Width - Theme::Gap - SaveAndLoadWidth);
        ImGui::EndGroup();
        ImGui::SameLine();
        std::erase_if(shown, [&](size_t i) { return !ListSearch_Matches(g_Menu.CodeSearch, codes.Cheats[i].Name); });
    }
    DrawSaveAndLoad(codes, has_search ? SaveAndLoadWidth : Width);
    ImGui::BeginChild("codes", ImVec2(Width, std::min((float)count, ShownCodes) * CodeHeight), ImGuiChildFlags_NavFlattened);
    if (shown.empty())
        ListSearch_DrawNothing();
    const float width = Width - Theme::GetScrollbarSpace(count, ShownCodes); // the same while searching, or the switches would move
    Theme::DrawListTop(width);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    for (const size_t i : shown)
        DrawCode(codes.Cheats[i], i, width);
    ImGui::PopStyleVar();
    ImGui::EndChild();
    if (shows_list)
        ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
    if (g_Menu.HasTooManyCodes)
        ImGui::TextColored(ImColor(Theme::ErrorColor), "Not enough space, turn off another cheat first");
    if (g_Menu.HasSaveFailed)
        ImGui::TextColored(ImColor(Theme::ErrorColor), "Can't save, see /logs/nx2-imgui-cheats.log");
    const auto stopped = std::find_if(codes.Cheats.begin(), codes.Cheats.end(), [&](const ListedCheat& cheat) { return cheat.Id == cheats.Status.StoppedId; });
    if (stopped != codes.Cheats.end())
        ImGui::TextColored(ImColor(Theme::ErrorColor), "\"%s\" has an infinite loop and was stopped", stopped->Name.c_str());
    if (R_FAILED(cheats.Status.CodesError))
        ImGui::TextColored(ImColor(Theme::ErrorColor), "Can't patch the game's code: 0x%x", cheats.Status.CodesError);
}

static bool Tab(const char* label, bool is_open)
{
    static constexpr float width = Width / 2;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    bool highlighted;
    const bool pressed = Theme::FlatButton(label, ImVec2(width, Theme::ControlHeight), ImVec2(2, 0), &highlighted);
    const ImVec2 text = ImGui::CalcTextSize(label);
    ImGui::GetWindowDrawList()->AddText(ImVec2(pos.x + (width - text.x) / 2, pos.y + (Theme::ControlHeight - text.y) / 2),
                                        ImGui::GetColorU32(is_open || highlighted ? IM_COL32_WHITE : Theme::DimColor), label);
    const ImVec2 line(pos.x, pos.y + Theme::ControlHeight + 4);
    Theme::DrawLine(line, width);
    if (is_open)
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(line.x, line.y - 2), ImVec2(line.x + width, line.y + 2), ImGui::GetColorU32(ImGuiCol_NavCursor));
    return pressed;
}

static void DrawTabs()
{
    // the file can change while this menu is closed
    if (NowNs() > g_Menu.CodesDrawnAt + 1000000000)
        CodeList_Read();
    g_Menu.CodesDrawnAt = NowNs();
    if (!g_Menu.HasTab)
        g_Menu.ShowsCodes = !CodeList_Get().Cheats.empty();
    g_Menu.HasTab = true;
    // a controller should start at what is in them
    ImGui::PushItemFlag(ImGuiItemFlags_NoNavDefaultFocus, true);
    const bool to_search = Tab("Memory search", !g_Menu.ShowsCodes);
    ImGui::SameLine(0, 0);
    const bool to_codes = Tab("Cheat codes", g_Menu.ShowsCodes);
    ImGui::PopItemFlag();
    if (to_search || to_codes)
        g_Menu.ShowsCodes = to_codes;
    ImGui::Dummy(ImVec2(0, 4));
}

static void DrawReady(Cheats& cheats)
{
    if (g_Menu.MadeModFor != cheats.ProgramId)
    {
        g_Menu.MadeModFor = cheats.ProgramId;
        Install_MakeMod(cheats.ProgramId, CheatHelper);
    }
    if (R_FAILED(cheats.Status.Error))
    {
        ImGui::TextColored(ImColor(Theme::ErrorColor), "The cheat helper failed to start: 0x%x", cheats.Status.Error);
        return;
    }
    if (g_Menu.Viewed != 0)
    {
        DrawMemory(cheats);
        DrawEdits(cheats, ShownEditsInMemory);
    }
    else
    {
        DrawTabs();
        if (g_Menu.ShowsCodes)
            DrawCodes(cheats);
        else
        {
            if (g_Menu.HasMatches)
                DrawResults(cheats);
            else
                DrawNewSearch();
            g_Menu.LastViewed = 0;
            DrawEdits(cheats, ShownEdits);
        }
    }

    u32 value;
    if (!DrawPad(cheats, &value))
        return;
    if (g_Pad.Edit < 0)
    {
        StartSearch(cheats, g_Menu.HasMatches ? CheatSearch_Value : CheatSearch_New, value);
        return;
    }
    CheatEdit& edit = cheats.Command.Edits[g_Pad.Edit];
    edit.Address = g_Pad.Address;
    edit.Type = g_Pad.Type;
    edit.Value = value;
    edit.Frozen = g_Pad.Freeze;
    edit.WriteId++;
    Cheats_Send();
}

static void DrawMenu()
{
    static u64 known_pid;
    const u64 pid = Overlay_GetStatus().GamePid;
    if (pid != known_pid)
        g_Menu = {};
    known_pid = pid;

    Cheats& cheats = Cheats_Update(pid);
    Theme::Push();
    ImGui::SetNextWindowPos(ImVec2(20, 20), ImGuiCond_Once);
    ImGui::SetNextWindowContentSize(ImVec2(Width, 0));
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, MaxHeight));
    if (Theme::BeginWindow("Cheats"))
    {
        Theme::AlignFirstText();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + Width);
        // so that a pad that was open doesn't come back in the next game
        ImGui::PushID((int)pid);
        switch (cheats.State)
        {
        case CheatsState_NoGame:    DrawNoGame(); break;
        case CheatsState_NoAccess:
            ImGui::Text("Can't attach to this game");
            Theme::SmallHint("Only Switch 2 games are supported, and kaiHEN's attach module has to be enabled.");
            break;
        case CheatsState_NoHelper:
        case CheatsState_OldHelper: DrawInstall(cheats); break;
        case CheatsState_Ready:     DrawReady(cheats); break;
        }
        // where no button has it, or imgui moves the highlight and shows a list of windows
        ImGui::Shortcut(ShortcutY.Key);
        ImGui::PopID();
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
    Theme::Pop();
}

// how many are on
static const char* Describe()
{
    const Cheats& cheats = Cheats_Update(Overlay_GetStatus().GamePid);
    if (cheats.State == CheatsState_NoGame)
        return "No game";
    if (cheats.State != CheatsState_Ready)
        return "";
    const auto& codes = CodeList_Get().Cheats;
    // the menu wasn't opened in this game yet, but the helper can run some since before the plugin was restarted
    if (codes.empty())
        CodeList_Read();
    const int count = std::count_if(std::begin(cheats.Command.Edits), std::end(cheats.Command.Edits), [](const CheatEdit& edit) { return edit.Address != 0 && edit.Frozen; }) +
                      std::count_if(codes.begin(), codes.end(), [](const ListedCheat& cheat) { return cheat.IsOn; });
    static char text[16];
    snprintf(text, sizeof(text), "%d on", count);
    return count != 0 ? text : "";
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-cheats";
    info.Title = "Cheats";
    info.Version = APP_VERSION;
    info.Author = "capibawa";
    info.Repository = "github.com/capibawa/nx2-imgui";
    info.OnDrawMenu = DrawMenu;
    info.OnDescribe = Describe;
    return Overlay_Run(info);
}
