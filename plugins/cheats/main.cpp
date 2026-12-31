// finds values in the memory of the game, changes and freezes them, and runs cheat codes

#include "bundled.h"
#include "cheats.h"
#include "clock.h"
#include "code_list.h"
#include "install.h"
#include "nx2-imgui/theme/search.h"
#include "nx2-imgui/theme/settings.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdio.h>
#include <string.h>
#include <utility>

static constexpr float Width = 548, MaxHeight = 692, PadWidth = 284, EnterWidth = 350;
static constexpr float ButtonWidth = 96, FreezeWidth = 80, CodeHeight = Theme::Settings::Height;
static constexpr float AddressWidth = 100, ValueHeight = 44, ValuePadding = 8, ValueSpace = 2;
static constexpr float ShownMatches = 3.5f, ShownEdits = 2.5f, ShownEditsInMemory = 1.5f; // half of one shows that there are more
static constexpr float ShownCodes = 8.5f;
static constexpr int ViewRows = 8;
static constexpr u64 ViewMargin = (CheatViewSize - ViewRows * 16) / 2; // or the page is empty for a moment after going up or down

static constexpr struct { CheatType Type; const char* Name; } Types[] =
{
    { CheatType_Int,   "32-bit integer" },
    { CheatType_Float, "32-bit float" },
    { CheatType_Short, "16-bit unsigned" },
    { CheatType_Byte,  "8-bit unsigned" },
};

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
    bool GoToTab; // the button with the focus is gone
    Theme::Search CodeSearch;
    int  NextEdit; // gets the focus of one that was removed. counts from 1
    // the page with the memory around a value
    u64  Viewed; // its address, 0 while the page is closed
    int  ViewType; // in the list above
    u64  Page; // the first address that is shown
    bool GoToViewed;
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

static void ShortcutSwitch(const char* name, bool* value, float width, ImGuiKey key)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::SetNextItemShortcut(key);
    Theme::Settings(width).Switch(name, value);
    Theme::DrawKeyIcon(ImVec2(pos.x + ImGui::CalcTextSize(name).x + Theme::Gap + ImGui::GetFontSize() / 2, pos.y + Theme::Settings::Height / 2), key);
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

// instead of a text field, so that a value can be frozen while it's changed, and the game is still visible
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
    ImGui::SetNextWindowContentSize(ImVec2(PadWidth - 2 * Theme::WindowPadding, 0));
    if (!ImGui::BeginPopup("pad"))
        return false;
    Theme::Detail::DrawPopupShadow();

    bool done = false;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const ImVec2 key_size(76, 52), wide((key_size.x * 3 + gap) / 2, 52);
    const float width = key_size.x * 3 + 2 * gap;
    Theme::AlignFirstText();
    *out = g_Pad.Value;
    const auto is_valid = [&] { return g_Pad.IsNew || Cheats_ParseValue(g_Pad.Type, g_Pad.Text, out); };
    char hint[40] = "New value";
    if (g_Pad.Edit < 0)
        strcpy(hint, "Value");
    else if (g_Menu.Viewed != 0)
        snprintf(hint, sizeof(hint), "New value at %lX", (unsigned long)g_Pad.Address); // only the lines have one there
    // in place of the hint, so that nothing moves
    if (!is_valid() && g_Pad.Text[0] != 0 && strcmp(g_Pad.Text, "-") != 0)
    {
        ImGui::PushFont(nullptr, Theme::SmallTextSize);
        Theme::TextColored(Theme::ErrorColor, "Invalid for this type");
        ImGui::PopFont();
    }
    else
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
        if (Theme::Button(keys[i], key_size))
            PressKey(keys[i][0]);
        ImGui::EndDisabled();
        if (i == 4 && ImGui::IsWindowAppearing())
            ImGui::SetItemDefaultFocus();
    }
    if (g_Pad.Edit >= 0)
        ShortcutSwitch("Freeze", &g_Pad.Freeze, width, ImGuiKey_GamepadL1);
    if (Theme::ShortcutButton("Delete", ImGuiKey_GamepadFaceLeft, wide, ImGuiInputFlags_Repeat))
        DeleteKey();
    ImGui::SameLine();
    ImGui::BeginDisabled(!is_valid()); // again, a key can have changed it
    if (Theme::MainShortcutButton(g_Pad.Edit < 0 ? "Search" : "Change", ImGuiKey_GamepadStart, wide))
    {
        done = true;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    if (g_Pad.Edit >= 0 && Theme::ShortcutButton("View memory", ImGuiKey_GamepadFaceUp, ImVec2(width, 0)))
    {
        ViewMemory(cheats, g_Pad.Address, g_Pad.Type);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    return done;
}

static constexpr const char* FailedText = "Failed, see /logs/nx2-imgui-cheats.log";

static void DrawRemoval()
{
    static constexpr float button_width = 168;
    char text[96] = "Remove from all games if one won't start\nor before deleting Cheats.";
    ImU32 color = Theme::DimColor;
    if (g_Menu.HasError)
    {
        snprintf(text, sizeof(text), "%s", FailedText);
        color = Theme::ErrorColor;
    }
    else if (g_Menu.WasRemoved && g_Menu.RemovedCount == 0)
        snprintf(text, sizeof(text), "The helper isn't installed in any game");
    else if (g_Menu.WasRemoved)
    {
        snprintf(text, sizeof(text), g_Menu.RemovedCount == 1 ? "Removed from 1 game" : "Removed from %d games", g_Menu.RemovedCount);
        color = Theme::GoodColor;
    }
    Theme::FooterHint(text, Width - button_width - Theme::Gap, color);
    // it has the highlight when the menu opens
    if (Theme::ConfirmButton("Remove helper", ImVec2(button_width, 0)))
    {
        g_Menu.RemovedCount = Install_RemoveAll(CheatHelper);
        g_Menu.HasError = g_Menu.RemovedCount < 0;
        g_Menu.WasRemoved = !g_Menu.HasError;
    }
}

static void DrawNoGame()
{
    Theme::Header({ .Name = "No game is running", .Text = "Start a Switch 2 game to use cheats" }, Width);
    Theme::Footer(DrawRemoval);
}

// true if the button was pressed, that and the warning can be left out
static bool DrawState(const Theme::RowInfo& state, const char* hint, const char* warning = nullptr, const char* button = nullptr)
{
    static constexpr float button_width = 112;
    bool is_pressed = false;
    Theme::Header(state, Width, button != nullptr ? button_width : 0, [&] { is_pressed = button != nullptr && Theme::MainButton(button, ImVec2(button_width, 0)); });
    Theme::SmallHint(hint);
    if (warning != nullptr)
        Theme::SmallHint(warning, Width, Theme::BusyColor);
    return is_pressed;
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
    const char* text = "Not installed in this game";
    ImU32 color = Theme::DimColor;
    const char* hint = "Cheats need this exefs module to read and write the game's memory. Restart the game after installing it.";
    const char* warning = "Don't play online while it's installed.";
    const char* button = "Install";
    if (g_Menu.Install == Install_Added)
    {
        text = "Restart the game to load it";
        color = Theme::BusyColor;
        hint = "If you already did, kaiHEN didn't load it.\nThe mod plugin can say why.";
        button = nullptr;
    }
    else if (g_Menu.Install == Install_Off)
    {
        text = "Turned off in the mod plugin";
        hint = "Restart the game after turning it on.";
        warning = "Don't play online while it's on.";
        button = "Turn on";
    }
    else if (g_Menu.Install == Install_Blocked)
    {
        text = "Another mod uses its file";
        color = Theme::ErrorColor;
        hint = "It can use a different one.\nRestart the game after installing it.";
    }
    else if (cheats.State == CheatsState_OldHelper)
    {
        text = "Doesn't match this plugin";
        color = Theme::BusyColor;
        hint = "It's from another version.\nRestart the game after updating it.";
        button = "Update";
    }
    if (g_Menu.HasError)
    {
        text = FailedText;
        color = Theme::ErrorColor;
    }
    if (!DrawState({ .Name = "Cheat helper", .Text = text, .Color = color, .HasDot = true }, hint, warning, button))
        return;
    g_Menu.HasError = !Install_Add(cheats.ProgramId, CheatHelper);
    if (!g_Menu.HasError)
        g_Menu.Install = Install_Added;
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
    Theme::SmallHint("Save your game first. A search can sometimes crash it.");
    // most searches are for the usual type, so the button gets the highlight
    ImGui::PushItemFlag(ImGuiItemFlags_NoNavDefaultFocus, true);
    DrawTypes(&g_Menu.Type, Width);
    ImGui::PopItemFlag();
    if (Theme::MainShortcutButton("Enter value", ImGuiKey_GamepadFaceUp, ImVec2(Width, 0)))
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

// inset keeps the background away from the lines between the rows. all of size can still be touched
static bool ValueButton(const char* label, ImVec2 size, ImVec2 inset, bool is_changed, bool is_viewed = false)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImRect box(pos.x + inset.x, pos.y + inset.y, pos.x + size.x - inset.x, pos.y + size.y - inset.y);
    ImDrawList* list = ImGui::GetWindowDrawList();
    if (is_viewed)
        list->AddRect(box.Min, box.Max, Theme::DimColor, Theme::ControlRadius, 2 * Theme::GetPixelSize());
    if (is_changed)
        list->AddRectFilled(box.Min, box.Max, ImGui::GetColorU32(Theme::EditedColor, 0.12f), Theme::ControlRadius);
    return Theme::FlatButton(label, size, inset);
}

// like in the other menus, the highlight is a bit wider than what is in the row
static bool ListRow(const char* label, ImVec2 size, bool is_changed = false)
{
    return ValueButton(label, size, ImVec2(-Theme::RowPadding, 4), is_changed);
}

static void DrawMatch(const Cheats& cheats, int index)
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
    if (ListRow(label, ImVec2(Width, ValueHeight), is_changed) && edit >= 0)
        OpenEditPad(edit, match.Address, command.Type, current, is_changed && command.Edits[edit].Frozen);
    if (match.Address == g_Menu.LastViewed)
        ImGui::FocusItem();

    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddText(ImVec2(pos.x, pos.y + (ValueHeight - ImGui::GetFontSize()) / 2), edit < 0 ? Theme::DimColor : is_changed ? Theme::EditedColor : Theme::TextColor, value);
    ImGui::PushFont(nullptr, Theme::SmallTextSize);
    list->AddText(ImVec2(pos.x + Width - ImGui::CalcTextSize(address).x, pos.y + (ValueHeight - Theme::SmallTextSize) / 2), Theme::DimColor, address);
    ImGui::PopFont();
}

static void DrawMatches(const Cheats& cheats)
{
    const int count = cheats.Status.KeptCount;
    const float start = ImGui::GetCursorPosX();
    ImGui::Text(count == 1 ? "1 result" : "%d results", count);
    ImGui::SameLine(start + Width - ImGui::CalcTextSize("Address").x);
    Theme::TextColored(Theme::DimColor, "Address");
    Theme::BeginScrollArea("matches", ImVec2(Width + Theme::GetScrollbarSpace(count, ShownMatches), std::min((float)count, ShownMatches) * ValueHeight));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    for (int i = 0; i < count; i++)
        DrawMatch(cheats, i);
    ImGui::PopStyleVar();
    Theme::EndScrollArea();
}

static void DrawResults(Cheats& cheats)
{
    const CheatStatus& status = cheats.Status;
    if (Cheats_IsSearching())
    {
        char text[32];
        snprintf(text, sizeof(text), "Searching, %u MB", status.SearchedMb);
        Theme::IndeterminateProgress(Width, text);
        Theme::SmallHint("The search pauses while the game is suspended.");
        if (Theme::ShortcutButton("New search", ImGuiKey_GamepadFaceLeft, ImVec2(Width, 0)))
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
        if (Theme::MainShortcutButton("Enter new value", ImGuiKey_GamepadFaceUp, ImVec2(EnterWidth, 0)))
            OpenSearchPad();
        ImGui::SameLine();
    }
    if (Theme::ShortcutButton("New search", ImGuiKey_GamepadFaceLeft, ImVec2(status.MatchCount > 0 ? Width - Theme::Gap - EnterWidth : Width, 0)))
        g_Menu.HasMatches = false;
    if (status.MatchCount == 0)
        return;
    ImGui::Spacing();
    Theme::SmallHint("Filter by change");
    // the same space around each text
    static constexpr float up_width = 160, down_width = 160, changed_width = 112, same_width = Width - 3 * Theme::Gap - up_width - down_width - changed_width;
    if (Theme::ShortcutButton("Increased", ImGuiKey_GamepadL1, ImVec2(up_width, 0)))
        StartSearch(cheats, CheatSearch_Increased, 0);
    ImGui::SameLine();
    if (Theme::ShortcutButton("Decreased", ImGuiKey_GamepadR1, ImVec2(down_width, 0)))
        StartSearch(cheats, CheatSearch_Decreased, 0);
    ImGui::SameLine();
    if (Theme::Button("Changed", ImVec2(changed_width, 0)))
        StartSearch(cheats, CheatSearch_Changed, 0);
    ImGui::SameLine();
    if (Theme::Button("Same", ImVec2(same_width, 0)))
        StartSearch(cheats, CheatSearch_Unchanged, 0);
}

static void DrawEdit(CheatEdit& edit, int index, int next)
{
    ImGui::PushID(index);
    const u32 current = Cheats_GetValue(index);
    char value[16], address[24];
    Cheats_FormatValue(edit.Type, current, value, sizeof(value));
    snprintf(address, sizeof(address), "%lX", (unsigned long)edit.Address);
    static constexpr ImVec2 size(ButtonWidth, 0);
    Theme::Row({ .Name = value, .Text = address, .Id = "" }, 2 * (ButtonWidth + Theme::Gap) + FreezeWidth, [&]
    {
        if (Theme::Button("Change", size))
            OpenEditPad(index, edit.Address, edit.Type, current, edit.Frozen);
        ImGui::SameLine();
        if (Theme::Button("Remove", size))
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
        ImGui::SameLine();
        if (Theme::Switch("##freeze", edit.Frozen, FreezeWidth))
        {
            edit.Value = current;
            edit.Frozen = !edit.Frozen;
            Cheats_Send();
        }
    });
    ImGui::PopID();
}

static void DrawEdits(Cheats& cheats, float shown)
{
    CheatEdit* edits = cheats.Command.Edits;
    const int count = (int)std::count_if(edits, edits + CheatEditCount, [](const CheatEdit& edit) { return edit.Address != 0; });
    if (count == 0)
        return;
    const float start = ImGui::GetCursorPosX();
    ImGui::Spacing();
    ImGui::Text("Edited values");
    ImGui::SameLine(start + Width - (FreezeWidth + ImGui::CalcTextSize("Freeze").x) / 2);
    Theme::TextColored(Theme::DimColor, "Freeze");
    Theme::BeginList("cheats", Width, count, shown);
    for (int i = 0, last = -1; i < CheatEditCount; i++)
    {
        if (edits[i].Address == 0)
            continue;
        const CheatEdit* next = std::find_if(edits + i + 1, edits + CheatEditCount, [](const CheatEdit& edit) { return edit.Address != 0; });
        DrawEdit(edits[i], i, next != edits + CheatEditCount ? next - edits : last);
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
    ImGui::PushID(index);
    // not disabled, or a controller can't get past it
    if (ValueButton("##value", size, ImVec2(0, ValueSpace), is_changed, is_viewed) && is_known && edit >= 0)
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
    ImGui::PushFont(nullptr, Theme::SmallTextSize);
    ImGui::PushStyleColor(ImGuiCol_Text, is_changed ? Theme::EditedColor : edit < 0 || !is_likely ? Theme::DimColor : Theme::TextColor);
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
    if (Theme::ShortcutButton("Up", ImGuiKey_GamepadL1, ImVec2(ButtonWidth, 0), ImGuiInputFlags_Repeat))
        GoToPage(cheats, g_Menu.Page - ViewRows * row_size);
    ImGui::SameLine();
    if (Theme::ShortcutButton("Down", ImGuiKey_GamepadR1, ImVec2(ButtonWidth, 0), ImGuiInputFlags_Repeat))
        GoToPage(cheats, g_Menu.Page + ViewRows * row_size);
    const int columns = row_size / GetTypeSize(Types[g_Menu.ViewType].Type);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    const float start = ImGui::GetCursorPosX();
    for (int i = 0; i < ViewRows; i++)
    {
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        char address[24];
        snprintf(address, sizeof(address), "%lX", (unsigned long)(g_Menu.Page + i * row_size));
        ImGui::GetWindowDrawList()->AddText(nullptr, Theme::SmallTextSize, ImVec2(pos.x, pos.y + (ValueHeight - Theme::SmallTextSize) / 2), Theme::DimColor, address);
        // next to each other, those that were changed would look like one
        ImGui::SetCursorPos(ImVec2(start + AddressWidth + ValueSpace, ImGui::GetCursorPosY() + ValueSpace));
        for (int j = 0; j < columns; j++)
        {
            if (j > 0)
                ImGui::SameLine(0, ValueSpace);
            DrawValue(cheats, i * columns + j, ImVec2((Width - AddressWidth) / columns - ValueSpace, ValueHeight - ValueSpace));
        }
    }
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0, 0)); // the space below it
}

static void DrawMemory(Cheats& cheats)
{
    char text[40];
    snprintf(text, sizeof(text), "Around %lX", (unsigned long)g_Menu.Viewed);
    const bool goes_back = Theme::Page({ "Memory", text }, Width, [&] { DrawValues(cheats); });
    if (!goes_back)
        return;
    g_Menu.Viewed = cheats.Command.ViewAddress = 0;
    Cheats_Send();
}

static void DrawCode(const ListedCheat& cheat, size_t index)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::PushID((int)index);
    // not disabled, or the list can't be dragged by it
    if (ListRow("##code", ImVec2(Width, CodeHeight)) && cheat.IsValid)
        g_Menu.HasTooManyCodes = !CodeList_SetOn(index, !cheat.IsOn);
    ImGui::PopID();
    // some files have so many that the picture would get too large
    if (!ImGui::IsItemVisible())
        return;

    static constexpr char mistake[] = "Invalid code";
    ImGui::PushFont(nullptr, Theme::SmallTextSize);
    const float control_width = cheat.IsValid ? Theme::SwitchSize.x : ImGui::CalcTextSize(mistake).x;
    ImGui::PopFont();
    const float center = pos.y + CodeHeight / 2, control = pos.x + Width - control_width;
    Theme::DrawText(ImVec2(pos.x, center - ImGui::GetFontSize() / 2), control - Theme::Gap - pos.x, cheat.Name.c_str(), cheat.IsValid ? Theme::TextColor : Theme::DimColor);
    if (!cheat.IsValid)
        return ImGui::GetWindowDrawList()->AddText(nullptr, Theme::SmallTextSize, ImVec2(control, center - Theme::SmallTextSize / 2), Theme::DimColor, mistake);
    Theme::DrawSwitch(ImVec2(control + Theme::SwitchSize.x / 2, center), cheat.IsOn);
}

// in place of the other two, or they could lose what is in the file
static void DrawRetry(const CodeList& codes)
{
    static constexpr ImVec2 size(104, 0);
    char text[96] = "The file can't be read.\nCheck it and choose Retry.";
    if (codes.SavedState == SaveState_Invalid)
        snprintf(text, sizeof(text), "Line %d contains an invalid entry.\nFix the file and choose Retry.", codes.InvalidLine);
    Theme::FooterHint(text, Width - size.x - Theme::Gap);
    // not the key of one of the others, or pressing it twice would do that too
    if (Theme::ShortcutButton("Retry", ImGuiKey_GamepadStart, size))
    {
        CodeList_RetrySaved();
        // or the focus goes to a cheat, and pressing it twice would turn that on
        g_Menu.GoToTab = codes.CanUseSaved() && ImGui::IsItemFocused();
    }
}

static void DrawSaveAndLoad(const CodeList& codes)
{
    static constexpr ImVec2 size(104, 0);
    char text[96] = "Cheats reset when the game closes.\nSave your selection to reuse it.";
    if (g_Menu.HasSaveFailed)
        snprintf(text, sizeof(text), "Can't save codes. See\n/logs/nx2-imgui-cheats.log");
    else if (codes.IsSaved && !codes.Saved.empty())
        snprintf(text, sizeof(text), "Selection saved. Use Load after\nrestarting the game.");
    else if (!codes.Saved.empty())
        snprintf(text, sizeof(text), "Load turns on %zu saved %s\nand turns off all others.", codes.Saved.size(), codes.Saved.size() == 1 ? "code" : "codes");
    Theme::FooterHint(text, Width - 2 * (size.x + Theme::Gap), g_Menu.HasSaveFailed ? Theme::ErrorColor : Theme::DimColor);
    // with their keys, or a controller would have to go through a long list to get here
    const bool are_any_on = std::any_of(codes.Cheats.begin(), codes.Cheats.end(), [](const ListedCheat& cheat) { return cheat.IsOn; });
    ImGui::BeginDisabled(!are_any_on || codes.IsSaved);
    if (Theme::ShortcutButton("Save", ImGuiKey_GamepadFaceLeft, size))
        g_Menu.HasSaveFailed = !CodeList_Save();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(codes.Saved.empty() || codes.IsSaved);
    if (Theme::ShortcutButton("Load", ImGuiKey_GamepadFaceUp, size))
        g_Menu.HasTooManyCodes = !CodeList_Load();
    ImGui::EndDisabled();
}

static void DrawCodes(const Cheats& cheats)
{
    const CodeList& codes = CodeList_Get();
    if (codes.HasError)
        return Theme::Message("Can't read the cheat file", Width, "See /logs/nx2-imgui-cheats.log", Theme::ErrorColor);
    // the others need a master code, there's nothing to choose
    static std::vector<size_t> shown;
    shown.clear();
    shown.reserve(codes.Cheats.size());
    for (size_t i = 0; i < codes.Cheats.size(); i++)
        if (!codes.Cheats[i].IsMaster || !codes.Cheats[i].IsValid)
            shown.push_back(i);
    if (shown.empty())
    {
        if (codes.Path.empty())
            return Theme::Message("Can't find the cheat file", Width, "The build ID of this game can't be read", Theme::ErrorColor);
        // the path is longer than a line
        const size_t name = codes.Path.rfind('/') + 1;
        const std::string text = (codes.HasFile ? "" : "Copy a cheat file to\n") + codes.Path.substr(0, name) + "\n" + codes.Path.substr(name);
        return Theme::Message(codes.HasFile ? "No cheats in the file" : "No cheats for this version of the game", Width, text.c_str());
    }
    const size_t count = shown.size();
    const bool has_search = count > Theme::SearchedRows;
    bool shows_list = false;
    if (has_search)
    {
        shows_list = Theme::SearchField("Search", &g_Menu.CodeSearch, Width);
        // also if a controller came to it. that one can only go on to a list that is in view
        shows_list |= ImGui::IsItemDeactivated() || ImGui::GetCurrentContext()->NavJustMovedToId == ImGui::GetItemID();
        std::erase_if(shown, [&](size_t i) { return !g_Menu.CodeSearch.Matches(codes.Cheats[i].Name.c_str()); });
    }
    // the same while searching, or the window would get narrower
    Theme::BeginScrollArea("codes", ImVec2(Width + Theme::GetScrollbarSpace(count, ShownCodes), std::min((float)count, ShownCodes) * CodeHeight));
    if (shown.empty())
        Theme::Placeholder("Nothing found");
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    // the clipper has to keep the row that a finger drags, or scrolling stops when it's out of view
    static int held = -1;
    ImGuiListClipper clipper;
    clipper.Begin(shown.size(), CodeHeight);
    if (held >= 0 && held < (int)shown.size())
        clipper.IncludeItemByIndex(held);
    held = -1;
    while (clipper.Step())
        for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++)
        {
            const size_t i = shown[row];
            DrawCode(codes.Cheats[i], i);
            if (ImGui::IsItemActive())
                held = row;
        }
    ImGui::PopStyleVar();
    Theme::EndScrollArea();
    if (shows_list)
        ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
    // small, so that the name of a cheat fits
    ImGui::PushFont(nullptr, Theme::SmallTextSize);
    if (g_Menu.HasTooManyCodes)
        Theme::TextColored(Theme::ErrorColor, "Not enough space, turn off another cheat first");
    const auto stopped = std::find_if(codes.Cheats.begin(), codes.Cheats.end(), [&](const ListedCheat& cheat) { return cheat.Id == cheats.Status.StoppedId; });
    if (stopped != codes.Cheats.end())
        Theme::TextColored(Theme::ErrorColor, "\"%s\" has an infinite loop and was stopped", stopped->Name.c_str());
    if (R_FAILED(cheats.Status.CodesError))
        Theme::TextColored(Theme::ErrorColor, "Can't patch the game's code: 0x%x", cheats.Status.CodesError);
    const bool can_use_saved = codes.CanUseSaved();
    if (!can_use_saved)
        Theme::TextColored(Theme::ErrorColor, "Couldn't read your saved selection:\n%s", codes.SavedPath.c_str());
    ImGui::PopFont();
    if (can_use_saved) // the text would no longer fit on the screen
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (Theme::RowHeight - Theme::ControlHeight) / 2);
    Theme::Footer([&] { can_use_saved ? DrawSaveAndLoad(codes) : DrawRetry(codes); });
}

static constexpr float TabHeight = 44;

// both are in one bar, and the open one looks like other buttons that are chosen
static bool Tab(const char* label, bool is_open)
{
    static constexpr float width = Width / 2, space = 3; // between it and the bar's edges
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList* list = ImGui::GetWindowDrawList();
    bool highlighted;
    const bool pressed = Theme::FlatButton(label, ImVec2(width, TabHeight), ImVec2(space, space), &highlighted);
    if (is_open)
    {
        const ImU32 color = !highlighted ? Theme::MainColor : ImGui::IsItemActive() ? Theme::MainActiveColor : Theme::MainHoveredColor;
        list->AddRectFilled(ImVec2(pos.x + space, pos.y + space), ImVec2(pos.x + width - space, pos.y + TabHeight - space), color, Theme::ControlRadius);
        // with a gap, or it couldn't be seen on blue
        if (highlighted)
            list->AddRect(pos, ImVec2(pos.x + width, pos.y + TabHeight), Theme::Detail::FocusColor, Theme::ControlRadius + space, 2 * Theme::GetPixelSize());
    }
    const ImVec2 text = ImGui::CalcTextSize(label);
    list->AddText(ImVec2(pos.x + (width - text.x) / 2, pos.y + (TabHeight - text.y) / 2),
                  ImGui::GetColorU32(is_open ? Theme::Detail::MainTextColor : highlighted ? ImU32(Theme::TextColor) : ImU32(Theme::DimColor)), label);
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
    const ImVec2 bar = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(bar, ImVec2(bar.x + Width, bar.y + TabHeight), Theme::Detail::FieldColor, Theme::ControlRadius + 3);
    // a controller should start at what is in them
    ImGui::PushItemFlag(ImGuiItemFlags_NoNavDefaultFocus, true);
    const bool to_search = Tab("Memory search", !g_Menu.ShowsCodes);
    ImGui::SameLine(0, 0);
    const bool to_codes = Tab("Cheat codes", g_Menu.ShowsCodes);
    if (std::exchange(g_Menu.GoToTab, false))
        ImGui::FocusItem();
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
        char text[32];
        snprintf(text, sizeof(text), "Failed to start: 0x%x", cheats.Status.Error);
        DrawState({ .Name = "Cheat helper", .Text = text, .Color = Theme::ErrorColor, .HasDot = true }, "Restart the game. If it happens again, close the game and remove the helper in this menu.");
        return;
    }
    Theme::AlignFirstText();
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
    const bool is_first_page = cheats.State != CheatsState_Ready || R_FAILED(cheats.Status.Error) || g_Menu.Viewed == 0;
    ImGui::SetNextWindowPos(ImVec2(20, 20), ImGuiCond_Once);
    ImGui::SetNextWindowSizeConstraints(ImVec2(Width + 2 * Theme::WindowPadding, 0), ImVec2(FLT_MAX, MaxHeight));
    if (Theme::BeginWindow("Cheats"))
    {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + Width);
        // so that a pad that was open doesn't come back in the next game
        ImGui::PushID((int)pid);
        switch (cheats.State)
        {
        case CheatsState_NoGame:    DrawNoGame(); break;
        case CheatsState_NoAccess:
            Theme::AlignFirstText();
            Theme::Message("Can't attach to this game", Width, "Only Switch 2 games are supported, and kaiHEN's attach module has to be enabled.", Theme::ErrorColor);
            break;
        case CheatsState_NoHelper:
        case CheatsState_OldHelper: DrawInstall(cheats); break;
        case CheatsState_Ready:     DrawReady(cheats); break;
        }
        // where no button has it, or imgui moves the highlight and shows a list of windows
        ImGui::Shortcut(ImGuiKey_GamepadFaceLeft);
        ImGui::PopID();
        ImGui::PopTextWrapPos();
    }
    Bundled::EndWindow(is_first_page);
}

static int g_OnCount; // when the list of plugins asked the last time

static const char* Describe()
{
    g_OnCount = 0;
    const Cheats& cheats = Cheats_Update(Overlay_GetStatus().GamePid);
    if (cheats.State == CheatsState_NoGame)
        return "No game";
    if (cheats.State != CheatsState_Ready)
        return "";
    const auto& codes = CodeList_Get().Cheats;
    // the menu wasn't opened in this game yet, but the helper can run some since before the plugin was restarted
    if (codes.empty())
        CodeList_Read();
    g_OnCount = std::count_if(std::begin(cheats.Command.Edits), std::end(cheats.Command.Edits), [](const CheatEdit& edit) { return edit.Address != 0 && edit.Frozen; }) +
                std::count_if(codes.begin(), codes.end(), [](const ListedCheat& cheat) { return cheat.IsOn; });
    static char text[16];
    snprintf(text, sizeof(text), "%d on", g_OnCount);
    return g_OnCount != 0 ? text : "";
}

int main()
{
    OverlayInfo info = Bundled::Info("nx2-imgui-cheats", "Cheats", DrawMenu);
    info.OnOpenMenu = [] { g_Menu.WasRemoved = g_Menu.HasError = false; };
    info.OnDescribe = Describe;
    info.OnGetDot = [] { return g_OnCount != 0 ? OverlayDot_Good : OverlayDot_None; };
    return Overlay_Run(info);
}
