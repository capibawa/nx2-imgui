// turns layeredfs mods on and off

#include "list_search.h"
#include "manager.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <algorithm>
#include <numeric>
#include <stdio.h>
#include <utility>

// at most. the lists of mods with thousands of files need more than the usual 6 MB
extern "C" { size_t __nx_heap_size = 0xA00000; }

static constexpr char  OwnName[] = "nx2-imgui-mods";
static constexpr float Width = 640, ButtonWidth = 104, PageButtonWidth = 144, ShownRows = 7.5f; // half of one shows that there are more
static constexpr float NameX = ControlHeight + Gap; // from the left

struct StateText
{
    ImU32       Color;
    std::string Text;
};

enum Page
{
    Page_Mods, // or the games
    Page_Details,
    Page_Sets,
};

static Page g_Page;
// where a controller goes on after coming back
static std::string g_LastMod;
static u64         g_LastGame; // that was highlighted, also if it wasn't opened
static u64         g_Shown;
static Page        g_LastPage;
static bool        g_IsNewPage, g_HasLostFocus; // what had it is gone
static float       g_KeptScroll = -1;
static ListSearch  g_GameSearch, g_ModSearch;

static int CountOn(const std::vector<Mod>& mods) { return std::count_if(mods.begin(), mods.end(), [](const Mod& mod) { return mod.IsWanted; }); }

static StateText GetOnText(const Manager& m, const Mod& mod, const ModPlan& plan)
{
    if (plan.LostCount == 0)
        return { GoodColor, "On" };
    const std::string winner = plan.Winner >= 0 ? m.Game.Mods[plan.Winner].Name : "other mods";
    if (plan.LostCount == mod.FileCount)
        return { BusyColor, "On, but all of its files come from " + winner };
    return { GoodColor, "On, " + std::to_string(plan.LostCount) + " of " + std::to_string(mod.FileCount) + " files come from " + winner };
}

static StateText GetStateText(const Manager& m, size_t index)
{
    const Mod& mod = m.Game.Mods[index];
    const ModPlan& plan = m.Plans[index];
    switch (m.Errors[index])
    {
    case ModError_CantMove:   return { ErrorColor, "Can't move its files, see /logs/nx2-imgui-mods.log" };
    case ModError_CantSave:   return { ErrorColor, "Can't save that, see /logs/nx2-imgui-mods.log" };
    case ModError_Incomplete: return { ErrorColor, "Some of its files were gone, copy it again" };
    default:                  break;
    }
    if (mod.FileCount == 0)
        return { DimColor, "Has nothing that kaiHEN can load" };
    if (plan.BlockedBy == Blocker_KaiMods && !mod.Placed.empty())
        return { ErrorColor, "KaiMods uses its files, turn it off there first" };
    const ImU32 blocked_color = mod.IsWanted ? ErrorColor : DimColor;
    if (plan.BlockedBy == Blocker_KaiMods)
        return { blocked_color, "Has the same files as a mod in KaiMods" };
    if (plan.BlockedBy == Blocker_Cheats)
        return { blocked_color, "Same file as the cheat helper, open the cheat menu" };
    if (!plan.NeedsMove())
        switch (m.PatchUses[index])
        {
        case PatchUse_None:         return mod.IsWanted ? GetOnText(m, mod, plan) : StateText{ DimColor, "Off" };
        case PatchUse_NotUsed:      return { ErrorColor, "On, but kaiHEN didn't patch the game's code" };
        case PatchUse_Replaced:     return { BusyColor, "On, but another mod patches the same code" };
        case PatchUse_OtherVersion: return { ErrorColor, "On, but its patch is for another version of the game" };
        case PatchUse_Used:         return plan.LostCount == 0 ? StateText{ GoodColor, "On, and the game's code is patched" } : GetOnText(m, mod, plan);
        default:                    return { BusyColor, "On, but can't check if its patch is used, see /logs" };
        }
    if (m.Running == m.Shown || m.Running == UnknownGame)
        return { BusyColor, !mod.IsWanted ? "Turns off when you close the game" : mod.IsInPlace() ? "Updates when you close the game" : "Turns on when you close the game" };
    return { BusyColor, !mod.IsWanted ? "Turning off..." : mod.IsInPlace() ? "Updating..." : "Turning on..." };
}

// below the game's name
static StateText GetGameText(const Manager& m)
{
    const std::vector<Mod>& mods = m.Game.Mods;
    if (mods.empty())
        return { DimColor, "No mods yet" };
    const std::string count = std::to_string(CountOn(mods)) + " of " + std::to_string(mods.size()) + " on";
    if (m.Started.Id != m.Shown || R_SUCCEEDED(m.Started.Error))
        return { CountOn(mods) != 0 ? GoodColor : DimColor, count };
    char text[64];
    snprintf(text, sizeof(text), ", but romfs files didn't load: 0x%x", m.Started.Error);
    return { ErrorColor, count + text };
}

// files in romfs only, kaihen doesn't count others
static std::string GetLoadedText(const LastStart& start)
{
    const std::string files = !start.IsUsed ? "no romfs files" : start.Files == 0 ? "romfs.bin" : std::to_string(start.Files) + (start.Files == 1 ? " romfs file" : " romfs files");
    return "kaiHEN loaded " + files + " at the last start of the game";
}

enum Mark
{
    Mark_Dot,
    Mark_Check,
    Mark_Choice, // one of the list
};

static void DrawMark(ImVec2 pos, Mark mark, ImU32 color, bool is_on)
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 center(pos.x + ControlHeight / 2, pos.y + ControlHeight / 2);
    if (mark == Mark_Dot)
        return list->AddCircleFilled(center, 6, color);
    const ImU32 frame = ImGui::GetColorU32(is_on ? ImGuiCol_CheckboxSelectedBg : ImGuiCol_FrameBg);
    if (mark == Mark_Choice)
    {
        list->AddCircleFilled(center, 14, frame);
        if (is_on)
            list->AddCircleFilled(center, 6, ImGui::GetColorU32(ImGuiCol_CheckMark));
        return;
    }
    ImGui::RenderFrame(pos, ImVec2(pos.x + ControlHeight, pos.y + ControlHeight), frame, true, ImGui::GetStyle().FrameRounding);
    if (is_on)
        ImGui::RenderCheckMark(list, ImVec2(pos.x + 6, pos.y + 6), ImGui::GetColorU32(ImGuiCol_CheckMark), ControlHeight - 12);
}

// all of it can be pressed, but for the button at its right if there is one
static bool DrawRow(const StateText& state, const char* name, Mark mark, bool is_on, float button_width, bool can_press = true)
{
    const ImVec2 start = ImGui::GetCursorPos(), screen = ImGui::GetCursorScreenPos();
    const float end = button_width != 0 ? Width - button_width - Gap : Width;
    // not disabled, or the list can't be dragged by it
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, !can_press);
    const bool pressed = RowButton(ImVec2(end, RowHeight), can_press);
    ImGui::PopItemFlag();
    DragList();
    ImGui::BeginDisabled(!can_press);
    DrawMark(ImVec2(screen.x, screen.y + (RowHeight - ControlHeight) / 2), mark, state.Color, is_on);
    ImGui::EndDisabled();
    if (!can_press)
        ImGui::PushStyleColor(ImGuiCol_Text, DimColor);
    // a game has an arrow at the right
    DrawRowText(screen, Width, NameX, mark == Mark_Dot ? end - 32 : end, state.Color, name, state.Text.c_str());
    ImGui::PopStyleColor(can_press ? 0 : 1);
    ImGui::SetCursorPos(ImVec2(start.x + end + Gap, start.y + (RowHeight - ControlHeight) / 2));
    return pressed;
}

// call it after an item of a list. imgui would scroll it to the middle, although it's shown already
static void GoBackToItem()
{
    ImGui::FocusItem();
    if (ImGui::GetCurrentWindow()->InnerRect.Contains(ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax())))
        g_KeptScroll = ImGui::GetScrollY();
}

static void DrawMod(const Manager& m, size_t index, bool has_details)
{
    const Mod& mod = m.Game.Mods[index];
    const ModPlan& plan = m.Plans[index];
    ImGui::PushID(mod.Name.c_str());
    const ImVec2 start = ImGui::GetCursorPos();
    // kaimods' files can't be moved away either
    const bool is_blocked = plan.BlockedBy != Blocker_None && (!mod.IsWanted || (!mod.Placed.empty() && plan.BlockedBy == Blocker_KaiMods));
    if (DrawRow(GetStateText(m, index), mod.Name.c_str(), Mark_Check, mod.IsWanted, has_details ? ButtonWidth : 0, (mod.IsWanted || mod.FileCount != 0) && !is_blocked))
        Manager_SetWanted(mod.Name, !mod.IsWanted);
    if (has_details)
    {
        if (ImGui::Button("Details", ImVec2(ButtonWidth, ControlHeight)))
        {
            Manager_ShowDetails(mod.Name);
            g_LastMod = mod.Name;
        }
        if (g_IsNewPage && g_LastPage == Page_Details && mod.Name == g_LastMod)
            GoBackToItem();
    }
    EndRow(start);
    ImGui::PopID();
}

static void DrawSet(const Manager& m, size_t index, const std::vector<ModSet>& sets)
{
    const ModSet& set = sets[index];
    static size_t next = SIZE_MAX; // to go on with after one was deleted
    static std::string removing; // pressed once
    ImGui::PushID(set.Name.c_str());
    const bool is_on = Manager_IsSetOn(set);
    StateText state = { is_on ? GoodColor : DimColor, "" };
    for (const std::string& name : set.Mods)
    {
        const bool is_there = std::any_of(m.Game.Mods.begin(), m.Game.Mods.end(), [&](const Mod& mod) { return IsSameName(mod.Name, name); });
        state.Text += (state.Text.empty() ? "" : ", ") + name + (is_there ? "" : " (gone)");
    }
    const ImVec2 start = ImGui::GetCursorPos();
    if (DrawRow(state, set.Name.c_str(), Mark_Choice, is_on, ButtonWidth) && !is_on)
        Manager_UseSet(set);
    if (g_IsNewPage && g_LastPage == Page_Sets && index == sets.size() - 1) // it was just saved
        GoBackToItem();
    const bool pressed = ImGui::Button(removing == set.Name ? "Sure?###delete" : "Delete###delete", ImVec2(ButtonWidth, ControlHeight));
    if (index == next)
    {
        ImGui::FocusItem();
        next = SIZE_MAX;
    }
    if (removing == set.Name && !ImGui::IsItemHovered() && !ImGui::IsItemFocused())
        removing.clear();
    if (pressed && removing != set.Name)
        removing = set.Name;
    else if (pressed)
    {
        removing.clear();
        Manager_RemoveSet(set.Name);
        g_HasLostFocus = sets.size() == 1;
        next = g_HasLostFocus ? SIZE_MAX : std::min(index, sets.size() - 2);
    }
    EndRow(start);
    ImGui::PopID();
}

static void DrawGame(const GameEntry& game, const char* name)
{
    ImGui::PushID((const void*)game.Id);
    StateText state = { game.OnCount != 0 ? GoodColor : DimColor, "All off" };
    if (!game.CanRead)
        state = { ErrorColor, "Can't read its mods, see /logs/nx2-imgui-mods.log" };
    else if (game.HasByHand)
        state = { GoodColor, "Other files on" };
    else if (game.OnCount != 0)
        state.Text = std::to_string(game.OnCount) + " of " + std::to_string(game.Count) + " on";
    const ImVec2 start = ImGui::GetCursorPos(), screen = ImGui::GetCursorScreenPos();
    if (DrawRow(state, name, Mark_Dot, false, 0))
        Manager_Show(game.Id);
    if (g_IsNewPage && game.Id == g_LastGame)
        GoBackToItem();
    else if (!g_IsNewPage && ImGui::IsItemFocused())
        g_LastGame = game.Id;
    // says that there is more
    const float x = screen.x + Width - 20, y = screen.y + RowHeight / 2;
    const ImVec2 arrow[] = { ImVec2(x, y - 8), ImVec2(x + 8, y), ImVec2(x, y + 8) };
    ImGui::GetWindowDrawList()->AddPolyline(arrow, 3, DimColor, 2.0f);
    EndRow(start);
    ImGui::PopID();
}

template<typename F> static void DrawList(const char* id, size_t count, float shown_rows, F&& draw_row, size_t hidden_count = 0)
{
    if (g_KeptScroll >= 0)
        ImGui::SetNextWindowScroll(ImVec2(0, std::exchange(g_KeptScroll, -1)));
    BeginList(id, Width + GetScrollbarSpace(count + hidden_count, shown_rows), count, shown_rows, hidden_count);
    for (size_t i = 0; i < count; i++)
        draw_row(i);
    EndList();
}

// with a search if it's long
template<typename N, typename F> static void DrawSearchedList(const char* id, std::vector<size_t> rows, ListSearch& search, const char* hint, float search_width, N&& get_name, F&& draw_row)
{
    const size_t count = rows.size();
    if (count <= SearchedRows)
        return DrawList(id, count, ShownRows, [&](size_t i) { draw_row(rows[i]); });
    ListSearch_Draw(search, hint, search_width);
    std::erase_if(rows, [&](size_t row) { return !ListSearch_Matches(search, get_name(row)); });
    // one row less, or the window gets too high
    static constexpr float shown_rows = ShownRows - 1;
    if (rows.empty())
        return DrawList(id, 1, shown_rows, [](size_t) { ListSearch_DrawNothing(); }, count - 1);
    DrawList(id, rows.size(), shown_rows, [&](size_t i) { draw_row(rows[i]); }, count - rows.size());
}

// the next list. it would start where the last game's was
static void ScrollToTop() { ImGui::SetNextWindowScroll(ImVec2(0, 0)); }

// by name, so that a mod stays where it is when another one wins
static std::vector<size_t> GetSorted(const std::vector<Mod>& mods)
{
    std::vector<size_t> sorted(mods.size());
    for (size_t i = 0; i < sorted.size(); i++)
        sorted[i] = i;
    std::sort(sorted.begin(), sorted.end(), [&](size_t a, size_t b) { return ComesBefore(mods[a].Name, mods[b].Name); });
    return sorted;
}

static void DrawFolderHint(const char* text, u64 id)
{
    char folder[96];
    snprintf(folder, sizeof(folder), "%s /kaihen/contents/%016lx/mods", text, (unsigned long)id);
    SmallHint(folder);
}

static void DrawMods(const Manager& m)
{
    static constexpr float button_width = (Width - Gap) / 2;
    const std::vector<Mod>& mods = m.Game.Mods;
    if (mods.empty())
        return DrawFolderHint("Add mods as folders in", m.Shown);
    if (g_IsNewPage && g_LastPage == Page_Mods)
        ScrollToTop();
    DrawSearchedList("mods", GetSorted(mods), g_ModSearch, "Search mods", Width, [&](size_t i) -> const std::string& { return mods[i].Name; }, [&](size_t i) { DrawMod(m, i, true); });

    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Gap);
    if (ImGui::Button("Sets", ImVec2(button_width, ControlHeight)))
    {
        g_Page = Page_Sets;
        Manager_ShowDetails("");
    }
    if (g_IsNewPage && g_LastPage == Page_Sets)
        ImGui::FocusItem();
    ImGui::SameLine(0, Gap);
    const bool are_off = CountOn(mods) == 0;
    ImGui::BeginDisabled(are_off && m.Game.AllOff.empty());
    if (ImGui::Button(are_off && !m.Game.AllOff.empty() ? "Turn back on###all" : "All off###all", ImVec2(button_width, ControlHeight)))
        are_off ? Manager_TurnBackOn() : Manager_TurnAllOff();
    ImGui::EndDisabled();
}

static std::string GetFactsText(const Manager& m, const Mod& mod)
{
    const std::string files = std::to_string(mod.FileCount) + (mod.FileCount == 1 ? " file" : " files");
    std::string text = files + ", " + GetSizeText(mod.Size);
    if (!m.HasDetails)
        return text;
    if (!m.Details.Version.empty())
        text += ", version " + m.Details.Version;
    if (!m.Details.Author.empty())
        text += ", by " + m.Details.Author;
    std::replace(text.begin(), text.end(), '\n', ' ');
    return text;
}

// whose files the game gets, of those that both have
static StateText GetRivalText(const Manager& m, size_t index, size_t other)
{
    const std::vector<Mod>& mods = m.Game.Mods;
    const PathHashes common = GetCommon(mods[index].Files, mods[other].Files);
    const auto count_used = [&](size_t mod) { return GetCommon(common, m.Plans[mod].Used).size(); };
    // the upper one's, unless a third mod has them too or it's blocked
    const size_t upper = std::min(index, other), winner = count_used(upper) != 0 ? upper : std::max(index, other), used = count_used(winner);
    std::string text;
    if (used == 0)
        text = common.size() == 1 ? "neither mod's file is used" : "neither mod's files are used";
    else
        text = (used == common.size() ? "" : std::to_string(used) + " of ") + std::to_string(common.size()) + (common.size() == 1 ? " file" : " files") + (used == 1 ? " comes from " : " come from ") + mods[winner].Name;
    if (!mods[index].IsWanted || !mods[other].IsWanted)
        return { DimColor, "If both are on, " + text };
    text[0] = ImToUpper(text[0]);
    return { used != 0 && winner == index ? GoodColor : BusyColor, text };
}

// a mod that has some of the same files. true if they should be swapped
static bool DrawRival(const Manager& m, size_t index, size_t other)
{
    const std::vector<Mod>& mods = m.Game.Mods;
    const StateText state = GetRivalText(m, index, other);
    ImGui::PushID(mods[other].Name.c_str());
    const ImVec2 start = ImGui::GetCursorPos(), screen = ImGui::GetCursorScreenPos();
    const float end = Width - ButtonWidth - Gap;
    DrawRowText(screen, Width, 0, end, state.Color, mods[other].Name.c_str(), state.Text.c_str());
    DragArea(end);
    ImGui::SetCursorPos(ImVec2(start.x + end + Gap, start.y + (RowHeight - ControlHeight) / 2));
    const bool swaps = ImGui::Button("Swap", ImVec2(ButtonWidth, ControlHeight));
    EndRow(start);
    ImGui::PopID();
    return swaps;
}

// or the window can get too high
static std::string ShortenToLines(const std::string& text, int max_lines)
{
    const char* const start = text.c_str(), *const end = start + text.size(), *line = start, *last = start;
    const auto find_wrap = [&](const char* from, float width) { return ImGui::GetFont()->CalcWordWrapPosition(ImGui::GetFontSize(), from, end, width); };
    for (int i = 0; i < max_lines && line != end; i++)
    {
        last = line;
        line = ImTextCalcWordWrapNextLineStart(find_wrap(line, Width), end);
    }
    // whole words, with space for the dots
    return line == end ? text : std::string(start, find_wrap(last, Width - ImGui::CalcTextSize("...").x)) + "...";
}

static void DrawDetails(const Manager& m, size_t index)
{
    const std::vector<Mod>& mods = m.Game.Mods;
    std::vector<size_t> rivals = GetSorted(mods);
    std::erase_if(rivals, [&](size_t other) { return other == index || GetCommon(mods[index].Files, mods[other].Files).empty(); });
    const std::string description = m.HasDetails ? ShortenToLines(m.Details.Description, 7) : "";

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    DrawMod(m, index, false);
    ImGui::PopStyleVar();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8);
    if (!description.empty())
    {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + Width);
        ImGui::TextUnformatted(description.c_str());
        ImGui::PopTextWrapPos();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8);
    }
    ImGui::PushFont(nullptr, SmallText);
    const std::string facts = ShortenToLines(GetFactsText(m, mods[index]), 2);
    ImGui::PopFont();
    SmallHint(facts.c_str());
    DrawFolderHint(mods[index].IsByHand ? "Add mods as folders in" : "In", m.Shown);
    if (m.Started.Id == m.Shown && !m.IsOff && R_SUCCEEDED(m.Started.Error))
        SmallHint(GetLoadedText(m.Started).c_str());
    if (rivals.empty())
        return;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Gap);
    ImGui::Text("Mods with the same files");
    if (g_IsNewPage)
        ScrollToTop();
    // after the list, it changes the order that the rows are drawn from
    size_t swapped = index;
    DrawList("rivals", rivals.size(), 3.5f, [&](size_t i)
    {
        if (DrawRival(m, index, rivals[i]))
            swapped = rivals[i];
    });
    if (swapped != index)
        Manager_Swap(index, swapped);
}

static void DrawSets(const Manager& m)
{
    const std::vector<ModSet> sets = m.Game.Sets; // the buttons change them
    if (!sets.empty())
    {
        if (g_IsNewPage && g_LastPage != Page_Sets)
            ScrollToTop();
        DrawList("sets", sets.size(), ShownRows, [&](size_t i) { DrawSet(m, i, sets); });
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Gap);
    }
    SmallHint("A set turns its mods on and all others off.");
    const bool are_off = CountOn(m.Game.Mods) == 0;
    ImGui::BeginDisabled(are_off || std::any_of(sets.begin(), sets.end(), Manager_IsSetOn));
    if (ImGui::Button("Save what's on now", ImVec2(Width, ControlHeight)))
    {
        Manager_AddSet();
        g_HasLostFocus = true; // the button is off now
    }
    ImGui::EndDisabled();
}

static void DrawGamePage(const Manager& m)
{
    const std::vector<Mod>& mods = m.Game.Mods;
    const size_t index = std::find_if(mods.begin(), mods.end(), [&](const Mod& mod) { return mod.Name == m.DetailsOf; }) - mods.begin();
    const StateText state = GetGameText(m);
    if (g_Page == Page_Details && index < mods.size())
    {
        if (DrawPage(Width, PageButtonWidth, state.Color, m.GameName.c_str(), state.Text.c_str(), "Back", [&] { DrawDetails(m, index); }))
        {
            g_Page = Page_Mods;
            Manager_ShowDetails("");
        }
    }
    else if (g_Page == Page_Sets)
    {
        if (DrawPage(Width, PageButtonWidth, state.Color, m.GameName.c_str(), state.Text.c_str(), "Back", [&] { DrawSets(m); }))
            g_Page = Page_Mods;
    }
    else if (DrawPage(Width, PageButtonWidth, state.Color, m.GameName.c_str(), state.Text.c_str(), "All games", [&] { DrawMods(m); }))
    {
        // the details that were about to open
        if (!m.DetailsOf.empty() && !Manager_CanShowDetails())
            return Manager_ShowDetails("");
        Manager_Show(0);
    }
}

static void DrawGames(const Manager& m)
{
    if (m.Games.empty())
    {
        AlignFirstText();
        return ImGui::Text("There are no mods in /kaihen/contents");
    }
    std::vector<size_t> rows(m.Games.size());
    std::iota(rows.begin(), rows.end(), 0);
    const float start = ImGui::GetCursorPosX();
    const bool has_search = rows.size() > SearchedRows;
    has_search ? ImGui::AlignTextToFramePadding() : AlignFirstText();
    ImGui::TextDisabled("Games with mods");
    if (has_search)
        ImGui::SameLine(start + Width - SearchWidth);
    if (g_IsNewPage && std::none_of(m.Games.begin(), m.Games.end(), [](const GameEntry& game) { return game.Id == g_LastGame; }))
        ScrollToTop();
    DrawSearchedList("games", rows, g_GameSearch, "Search", SearchWidth, [&](size_t i) -> const std::string& { return m.GameNames[i]; }, [&](size_t i) { DrawGame(m.Games[i], m.GameNames[i].c_str()); });
}

// or it would stay at a button that is gone
static void ResetFocus(const Manager& m)
{
    static bool was_read;
    static Page page;
    g_IsNewPage = std::exchange(g_HasLostFocus, false) || (m.IsRead && (!was_read || m.Shown != g_Shown || g_Page != page));
    g_LastPage = page;
    if (g_IsNewPage)
    {
        ImGui::FocusWindow(ImGui::GetCurrentWindow());
        ImGui::NavInitWindow(ImGui::GetCurrentWindow(), true);
    }
    was_read = m.IsRead;
    if (m.Shown != g_Shown)
        g_ModSearch = {};
    g_Shown = m.Shown;
    if (g_LastGame == 0)
        g_LastGame = m.Shown;
    page = g_Page;
}

static void OpenMenu()
{
    Manager_Open();
    g_GameSearch = g_ModSearch = {};
    g_Page = Page_Mods;
    g_HasLostFocus = true;
}

static void DrawMenu()
{
    const Manager& m = Manager_Lock();
    PushTheme();
    ImGui::SetNextWindowPos(ImVec2(640, 360), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    // as wide as its rows or text, but even
    const auto make_even = [](ImGuiSizeCallbackData* data) { data->DesiredSize.x = ImCeil(data->DesiredSize.x / 2) * 2; };
    ImGui::SetNextWindowSizeConstraints(ImVec2(Width + 2 * ImGui::GetStyle().WindowPadding.x, 0), ImVec2(FLT_MAX, FLT_MAX), make_even);
    if (BeginWindow("Mods", ImGuiWindowFlags_NoMove))
    {
        const auto is_shown = [&](const Mod& mod) { return mod.Name == m.DetailsOf; };
        if (g_Page == Page_Mods && Manager_CanShowDetails())
            g_Page = Page_Details;
        if (!m.IsRead || m.Shown != g_Shown || (g_Page == Page_Details && std::none_of(m.Game.Mods.begin(), m.Game.Mods.end(), is_shown)))
            g_Page = Page_Mods;
        ResetFocus(m);
        if (!m.IsRead || !m.CanRead)
            AlignFirstText();
        if (!m.IsRead)
            ImGui::Text("Reading the SD card...");
        else if (!m.CanRead)
        {
            ImGui::TextColored(ImColor(ErrorColor), "Can't read the mods, see /logs/%s.log", OwnName);
            if (m.Shown != 0 && BackButton("All games", PageButtonWidth))
                Manager_Show(0);
        }
        else if (m.Shown != 0)
            DrawGamePage(m);
        else
            DrawGames(m);
        if (m.IsRead && (m.IsOff || m.HasTooManyPatches))
        {
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Gap);
            ImGui::TextColored(ImColor(ErrorColor), m.IsOff ? "kaiHEN loads no mods now, see /kaihen/layeredfs/status.txt" : "Too many files in /kaihen/exefs_patches, kaiHEN uses none");
        }
    }
    ImGui::End();
    PopTheme();
    Manager_Unlock();
}

int main()
{
    const Result rc = Manager_Start();
    if (R_FAILED(rc))
        return rc;
    OverlayInfo info = {};
    info.Name = OwnName;
    info.Title = "Mods";
    info.Version = APP_VERSION;
    info.Author = "capibawa";
    info.Repository = "github.com/capibawa/nx2-imgui";
    info.OnDrawMenu = DrawMenu;
    info.OnOpenMenu = OpenMenu;
    return Overlay_Run(info);
}
