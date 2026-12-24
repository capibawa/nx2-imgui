// turns layeredfs mods on and off

#include "manager.h"
#include "overlay.h"
#include "theme.h"
#include <algorithm>
#include <stdio.h>
#include <utility>

// the lists of mods with thousands of files need more than the usual 6 MB
extern "C" { size_t __nx_heap_size = 0xA00000; }

static constexpr char  OwnName[] = "nx2-imgui-mods";
static constexpr float Width = 640, ButtonWidth = 104, PageButtonWidth = 120, ShownRows = 7.5f; // half of one shows that there are more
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
static u64         g_LastGame, g_Shown;
static Page        g_LastPage;
static bool        g_IsNewPage, g_HasLostFocus; // what had it is gone
static float       g_KeptScroll = -1;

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
    case ModError_Incomplete: return { ErrorColor, "Some of its files were gone. Copy it again" };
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
        return { DimColor, count };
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

static void DrawHighlight(const ImRect& row, ImGuiID id, bool is_filled)
{
    static constexpr float inset = (RowHeight - ControlHeight) / 2 - RowSpace;
    const ImRect box(row.Min.x - RowSpace, row.Min.y + inset, row.Max.x + RowSpace, row.Max.y - inset);
    const float rounding = ImGui::GetStyle().WindowRounding;
    // imgui scrolls to the button in a row, so the highlight of the first one shown starts above the list
    const ImRect clip = ImGui::GetCurrentWindow()->ClipRect;
    ImGui::PushClipRect(ImVec2(clip.Min.x, clip.Min.y - RowSpace), clip.Max, false);
    if (is_filled)
        ImGui::GetWindowDrawList()->AddRectFilled(box.Min, box.Max, ImGui::GetColorU32(ImGuiCol_FrameBgHovered), rounding);
    ImGui::RenderNavCursor(box, id, ImGuiNavRenderCursorFlags_Compact, rounding);
    ImGui::PopClipRect();
}

static bool RowButton(ImVec2 size, bool can_press)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    // as high as the button next to it, or up and down go from that one to the row
    const float space = (RowHeight - ControlHeight) / 2;
    const ImRect box(pos, ImVec2(pos.x + size.x, pos.y + size.y)), nav_box(pos.x, pos.y + space, pos.x + size.x, pos.y + size.y - space);
    const ImGuiID id = ImGui::GetID("row");
    ImGui::ItemSize(size);
    if (!ImGui::ItemAdd(box, id, &nav_box))
        return false;
    bool hovered, held;
    const bool pressed = ImGui::ButtonBehavior(box, id, &hovered, &held);
    DrawHighlight(box, id, can_press && (held || hovered));
    return pressed && can_press && !WasDragged();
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
    // a game has an arrow at the right
    DrawRowText(screen, Width, NameX, mark == Mark_Dot ? end - 32 : end, state.Color, name, state.Text.c_str());
    ImGui::SetCursorPos(ImVec2(start.x + end + Gap, start.y + (RowHeight - ControlHeight) / 2));
    return pressed;
}

static void EndRow(ImVec2 start)
{
    ImGui::SetCursorPos(ImVec2(start.x, start.y + RowHeight));
    ImGui::Dummy(ImVec2(0, 0));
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
    // says that there is more
    const float x = screen.x + Width - 20, y = screen.y + RowHeight / 2;
    const ImVec2 arrow[] = { ImVec2(x, y - 8), ImVec2(x + 8, y), ImVec2(x, y + 8) };
    ImGui::GetWindowDrawList()->AddPolyline(arrow, 3, DimColor, 2.0f);
    EndRow(start);
    ImGui::PopID();
}

template<typename F> static void DrawList(const char* id, size_t count, float shown_rows, F&& draw_row)
{
    if (g_KeptScroll >= 0)
        ImGui::SetNextWindowScroll(ImVec2(0, std::exchange(g_KeptScroll, -1)));
    BeginList(id, Width + GetScrollbarSpace(count, shown_rows), count, shown_rows);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    for (size_t i = 0; i < count; i++)
        draw_row(i);
    ImGui::PopStyleVar();
    EndList();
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

// the button is drawn after everything else, so that a controller starts below it. b does the same
template<typename F> static bool DrawPage(const std::string& title, const StateText& state, const char* button, F&& draw)
{
    // the button starts where other pages do
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - (RowHeight - ControlHeight) / 2);
    const ImVec2 start = ImGui::GetCursorPos();
    DrawRowText(ImGui::GetCursorScreenPos(), 0, 0, Width - PageButtonWidth - Gap, state.Color, title.c_str(), state.Text.c_str());
    ImGui::SetCursorPos(ImVec2(start.x, start.y + RowHeight));
    draw();
    const ImVec2 after = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(start.x + Width - PageButtonWidth, start.y + (RowHeight - ControlHeight) / 2));
    const bool pressed = ImGui::Button(button, ImVec2(PageButtonWidth, ControlHeight)) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false);
    ImGui::SetCursorPos(ImVec2(after.x, after.y - ImGui::GetStyle().ItemSpacing.y));
    ImGui::Dummy(ImVec2(0, 0));
    return pressed;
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
    const std::vector<size_t> sorted = GetSorted(mods);
    if (g_IsNewPage && g_LastPage == Page_Mods)
        ScrollToTop();
    DrawList("mods", mods.size(), ShownRows, [&](size_t i) { DrawMod(m, sorted[i], true); });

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

static std::string GetSizeText(u64 size)
{
    char text[32];
    if (size < 1000000)
        snprintf(text, sizeof(text), "%.1f KB", size / 1e3);
    else
        snprintf(text, sizeof(text), size < 1000000000 ? "%.1f MB" : "%.2f GB", size < 1000000000 ? size / 1e6 : size / 1e9);
    return text;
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
    const bool wins = winner == index, are_on = mods[index].IsWanted && mods[other].IsWanted;
    const std::string count = std::to_string(common.size());
    std::string text;
    if (used == 0)
        text = common.size() == 1 ? "Neither mod's file is used" : "Neither mod's files are used";
    else if (used == common.size())
        text = (wins ? "This mod's " : "Its ") + (used == 1 ? "file is used" : count + " files are used");
    else
        text = std::to_string(used) + " of " + (wins ? "this mod's " : "its ") + count + (used == 1 ? " files is used" : " files are used");
    if (!are_on)
        return { DimColor, text + " if both are on" };
    return used != 0 && wins ? StateText{ GoodColor, text } : StateText{ BusyColor, text + (used != 0 ? " instead" : "") };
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
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::InvisibleButton("drag", ImVec2(end, RowHeight));
    ImGui::PopItemFlag();
    DragList();
    ImGui::SetCursorPos(ImVec2(start.x + end + Gap, start.y + (RowHeight - ControlHeight) / 2));
    const bool swaps = ImGui::Button("Swap", ImVec2(ButtonWidth, ControlHeight));
    EndRow(start);
    ImGui::PopID();
    return swaps;
}

// or the window can get too high
static std::string ShortenToLines(const std::string& text, int max_lines)
{
    const char* const start = text.c_str(), *const end = start + text.size(), *line = start;
    for (int i = 0; i < max_lines && line != end; i++)
        line = ImTextCalcWordWrapNextLineStart(ImGui::GetFont()->CalcWordWrapPosition(ImGui::GetFontSize(), line, end, Width), end);
    return line == end ? text : Shorten(text, line - start - strlen("..."));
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
    SmallHint(GetFactsText(m, mods[index]).c_str());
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
        if (g_IsNewPage)
            ScrollToTop();
        DrawList("sets", sets.size(), ShownRows, [&](size_t i) { DrawSet(m, i, sets); });
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Gap);
    }
    SmallHint("A set turns on the mods in it, and all others off.");
    const bool are_off = CountOn(m.Game.Mods) == 0;
    ImGui::BeginDisabled(are_off || std::any_of(sets.begin(), sets.end(), Manager_IsSetOn));
    if (ImGui::Button("Save what's on now", ImVec2(Width, ControlHeight)))
        Manager_AddSet();
    ImGui::EndDisabled();
}

static void DrawGamePage(const Manager& m)
{
    const std::vector<Mod>& mods = m.Game.Mods;
    const size_t index = std::find_if(mods.begin(), mods.end(), [&](const Mod& mod) { return mod.Name == m.DetailsOf; }) - mods.begin();
    const StateText state = GetGameText(m);
    if (g_Page == Page_Details && index < mods.size())
    {
        if (DrawPage(m.GameName, state, "Back", [&] { DrawDetails(m, index); }))
        {
            g_Page = Page_Mods;
            Manager_ShowDetails("");
        }
    }
    else if (g_Page == Page_Sets)
    {
        if (DrawPage(m.GameName, state, "Back", [&] { DrawSets(m); }))
            g_Page = Page_Mods;
    }
    else if (DrawPage(m.GameName, state, "All games", [&] { DrawMods(m); }))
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
        return ImGui::Text("There are no mods in /kaihen/contents.");
    ImGui::TextDisabled("Games with mods");
    if (g_IsNewPage && std::none_of(m.Games.begin(), m.Games.end(), [](const GameEntry& game) { return game.Id == g_LastGame; }))
        ScrollToTop();
    DrawList("games", m.Games.size(), ShownRows, [&](size_t i) { DrawGame(m.Games[i], m.GameNames[i].c_str()); });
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
    g_Shown = m.Shown;
    if (m.Shown != 0)
        g_LastGame = m.Shown;
    page = g_Page;
}

static void DrawMenu()
{
    const Manager& m = Manager_Lock();
    PushTheme();
    ImGui::SetNextWindowPos(ImVec2(640, 360), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    // as wide as its rows or text, but even
    const auto make_even = [](ImGuiSizeCallbackData* data) { data->DesiredSize.x = ImCeil(data->DesiredSize.x / 2) * 2; };
    ImGui::SetNextWindowSizeConstraints(ImVec2(Width + 2 * ImGui::GetStyle().WindowPadding.x, 0), ImVec2(FLT_MAX, FLT_MAX), make_even);
    if (ImGui::Begin("Mods", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse))
    {
        const auto is_shown = [&](const Mod& mod) { return mod.Name == m.DetailsOf; };
        if (g_Page == Page_Mods && Manager_CanShowDetails())
            g_Page = Page_Details;
        if (!m.IsRead || m.Shown != g_Shown || (g_Page == Page_Details && std::none_of(m.Game.Mods.begin(), m.Game.Mods.end(), is_shown)))
            g_Page = Page_Mods;
        ResetFocus(m);
        if (!m.IsRead || !m.CanRead || m.Shown == 0)
            AlignFirstText();
        if (!m.IsRead)
            ImGui::Text("Reading the SD card...");
        else if (!m.CanRead)
        {
            ImGui::Text("Can't read the mods, see /logs/%s.log", OwnName);
            if (m.Shown != 0 && (ImGui::Button("All games", ImVec2(PageButtonWidth, ControlHeight)) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false)))
                Manager_Show(0);
        }
        else if (m.Shown != 0)
            DrawGamePage(m);
        else
            DrawGames(m);
        if (m.IsRead && m.IsOff)
            ImGui::TextColored(ImColor(ErrorColor), "kaiHEN loads no mods now, see /kaihen/layeredfs/status.txt");
        else if (m.IsRead && m.HasTooManyPatches)
            ImGui::TextColored(ImColor(ErrorColor), "Too many files in /kaihen/exefs_patches, kaiHEN uses none");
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
    info.DrawMenu = DrawMenu;
    return Overlay_Run(info);
}
