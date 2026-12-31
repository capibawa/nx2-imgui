// turns layeredfs mods on and off

#include "bundled.h"
#include "manager.h"
#include "nx2-imgui/theme/search.h"
#include <algorithm>
#include <stdio.h>
#include <utility>

// at most. the lists of mods with thousands of files need more than the usual 6 MB
extern "C" { size_t __nx_heap_size = 0xA00000; }

static constexpr char  OwnName[] = "nx2-imgui-mods";
static constexpr char  CantReadGame[] = "Can't read mods. See /logs/nx2-imgui-mods.log";
static constexpr float Width = 680, ButtonWidth = 104, ShownRows = 7.5f; // half of one shows that there are more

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
static Theme::Search g_GameSearch, g_ModSearch;

static int CountOn(const std::vector<Mod>& mods) { return std::count_if(mods.begin(), mods.end(), [](const Mod& mod) { return mod.IsWanted; }); }

static StateText GetOnText(const Manager& m, const Mod& mod, const ModPlan& plan)
{
    if (plan.LostCount == 0)
        return {};
    const std::string winner = plan.Winner >= 0 ? m.Game.Mods[plan.Winner].Name : "other mods";
    if (plan.LostCount == mod.FileCount)
        return { Theme::BusyColor, "All files come from " + winner };
    return { Theme::BusyColor, std::to_string(plan.LostCount) + " of " + std::to_string(mod.FileCount) + " files come from " + winner };
}

static StateText GetStateText(const Manager& m, size_t index)
{
    const Mod& mod = m.Game.Mods[index];
    const ModPlan& plan = m.Plans[index];
    switch (m.Errors[index])
    {
    case ModError_CantMove:   return { Theme::ErrorColor, "Can't move files. See /logs/nx2-imgui-mods.log" };
    case ModError_CantSave:   return { Theme::ErrorColor, "Can't save changes. See /logs/nx2-imgui-mods.log" };
    case ModError_Incomplete: return { Theme::ErrorColor, "Missing files. Copy the mod again." };
    default:                  break;
    }
    if (mod.FileCount == 0)
        return { Theme::DimColor, "No files kaiHEN can load" };
    if (plan.BlockedBy == Blocker_KaiMods && !mod.Placed.empty())
        return { Theme::ErrorColor, "Turn this mod off in KaiMods first." };
    const ImU32 blocked_color = mod.IsWanted ? Theme::ErrorColor : Theme::DimColor;
    if (plan.BlockedBy == Blocker_KaiMods)
        return { blocked_color, "Conflicts with a mod in KaiMods" };
    if (plan.BlockedBy == Blocker_Cheats)
        return { blocked_color, "Conflicts with the cheat helper. Open Cheats." };
    if (!plan.NeedsMove())
        switch (m.PatchUses[index])
        {
        case PatchUse_None:         return mod.IsWanted ? GetOnText(m, mod, plan) : StateText{};
        case PatchUse_NotUsed:      return { Theme::ErrorColor, "kaiHEN didn't apply this patch" };
        case PatchUse_Replaced:     return { Theme::BusyColor, "Another mod patches the same code" };
        case PatchUse_OtherVersion: return { Theme::ErrorColor, "Patch is for a different game version" };
        case PatchUse_Used:         return plan.LostCount == 0 ? StateText{ Theme::GoodColor, "Patch applied" } : GetOnText(m, mod, plan);
        default:                    return { Theme::BusyColor, "Can't verify the patch, see /logs" };
        }
    if (m.Running == m.Shown || m.Running == UnknownGame)
        return { Theme::BusyColor, !mod.IsWanted ? "Turns off when you close the game" : mod.IsInPlace() ? "Updates when you close the game" : "Turns on when you close the game" };
    return { Theme::BusyColor, !mod.IsWanted ? "Turning off..." : mod.IsInPlace() ? "Updating..." : "Turning on..." };
}

// below the game's name
static StateText GetGameText(const Manager& m)
{
    const std::vector<Mod>& mods = m.Game.Mods;
    if (!m.CanRead)
        return { Theme::ErrorColor, CantReadGame };
    if (mods.empty())
        return { Theme::DimColor, "No mods yet" };
    const int on = CountOn(mods);
    const std::string count = std::to_string(on) + " of " + std::to_string(mods.size()) + " on";
    // DrawProblem() says why nothing is loaded
    if (m.IsOff)
        return { Theme::DimColor, count };
    if (m.Started.Id != m.Shown || R_SUCCEEDED(m.Started.Error))
        return { on != 0 ? Theme::GoodColor : Theme::DimColor, count };
    char text[64];
    snprintf(text, sizeof(text), ", but romfs files didn't load: 0x%x", m.Started.Error);
    return { Theme::ErrorColor, count + text };
}

// files in romfs only, kaihen doesn't count others
static std::string GetLoadedText(const LastStart& start)
{
    const std::string files = !start.IsUsed ? "no romfs files" : start.Files == 0 ? "romfs.bin" : std::to_string(start.Files) + (start.Files == 1 ? " romfs file" : " romfs files");
    return "kaiHEN loaded " + files + " at the last start of the game";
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
    const StateText state = GetStateText(m, index);
    // kaimods' files can't be moved away either
    const bool is_blocked = plan.BlockedBy != Blocker_None && (!mod.IsWanted || (!mod.Placed.empty() && plan.BlockedBy == Blocker_KaiMods));
    const bool is_disabled = (!mod.IsWanted && mod.FileCount == 0) || is_blocked;
    const bool is_pressed = Theme::RowSwitch({ .Name = mod.Name.c_str(), .Text = state.Text.c_str(), .Color = state.Color, .IsDisabled = is_disabled }, mod.IsWanted, has_details ? ButtonWidth : 0, [&]
    {
        if (Theme::Button("Details", ImVec2(ButtonWidth, 0)))
        {
            Manager_ShowDetails(mod.Name);
            g_LastMod = mod.Name;
        }
        if (g_IsNewPage && g_LastPage == Page_Details && mod.Name == g_LastMod)
            GoBackToItem();
    });
    if (is_pressed)
        Manager_SetWanted(mod.Name, !mod.IsWanted);
}

// true if the set should be deleted after the list
static bool DrawSet(const Manager& m, size_t index, bool focus_delete)
{
    const ModSet& set = m.Game.Sets[index];
    const bool is_on = Manager_IsSetOn(set);
    std::string mods;
    for (const std::string& name : set.Mods)
    {
        const bool is_there = std::any_of(m.Game.Mods.begin(), m.Game.Mods.end(), [&](const Mod& mod) { return IsSameName(mod.Name, name); });
        if (!mods.empty())
            mods += ", ";
        mods += name;
        if (!is_there)
            mods += " (gone)";
    }
    bool deleted = false;
    const auto draw_delete = [&]
    {
        deleted = Theme::ConfirmButton("Delete", ImVec2(ButtonWidth, 0));
        if (focus_delete)
            ImGui::FocusItem();
    };
    if (Theme::RowChoice({ set.Name.c_str(), mods.c_str() }, is_on, ButtonWidth, draw_delete) && !is_on)
        Manager_UseSet(set);
    if (g_IsNewPage && g_LastPage == Page_Sets && index == m.Game.Sets.size() - 1) // it was just saved
        GoBackToItem();
    return deleted;
}

static void DrawGame(const GameEntry& game, const char* name, bool is_off)
{
    ImGui::PushID((const void*)game.Id);
    const ImU32 on_color = is_off ? Theme::DimColor : Theme::GoodColor;
    StateText state = { game.OnCount != 0 ? on_color : Theme::DimColor, "All off" };
    if (!game.CanRead)
        state = { Theme::ErrorColor, CantReadGame };
    else if (game.HasByHand)
        state = { on_color, "Other files on" };
    else if (game.OnCount != 0)
        state.Text = std::to_string(game.OnCount) + " of " + std::to_string(game.Count) + " on";
    if (Theme::RowLink({ .Name = name, .Text = state.Text.c_str(), .Color = state.Color, .HasDot = true, .Id = "" }))
        Manager_Show(game.Id);
    if (g_IsNewPage && game.Id == g_LastGame)
        GoBackToItem();
    else if (!g_IsNewPage && ImGui::IsItemFocused())
        g_LastGame = game.Id;
    ImGui::PopID();
}

template<typename F> static void DrawList(const char* id, size_t count, float shown_rows, F&& draw_row, size_t hidden_count = 0)
{
    if (g_KeptScroll >= 0)
        ImGui::SetNextWindowScroll(ImVec2(0, std::exchange(g_KeptScroll, -1)));
    Theme::BeginList(id, Width, count, shown_rows, hidden_count);
    for (size_t i = 0; i < count; i++)
        draw_row(i);
    Theme::EndList();
}

// games are sorted already. mods are sorted by name here, or a row would move when its priority changes
template<typename F> static void DrawSearchedList(const Manager& m, const char* id, Theme::Search& search, const char* hint, float search_width, F&& draw_row)
{
    const bool games = m.Shown == 0;
    const auto& mods = m.Game.Mods;
    const size_t count = games ? m.Games.size() : mods.size();
    const bool has_search = count > Theme::SearchedRows;
    if (has_search && Theme::SearchField(hint, &search, search_width))
        m.Rows.reset();
    if (!m.Rows)
    {
        auto& rows = m.Rows.emplace();
        rows.reserve(count);
        for (size_t i = 0; i < count; i++)
            if (!has_search || search.Matches((games ? m.GameNames[i] : mods[i].Name).c_str()))
                rows.push_back(i);
        if (!games)
            std::sort(rows.begin(), rows.end(), [&](size_t a, size_t b) { return ComesBefore(mods[a].Name, mods[b].Name); });
    }
    const auto& rows = *m.Rows;
    // one row less, or the window gets too high
    const float shown_rows = has_search ? ShownRows - 1 : ShownRows;
    if (rows.empty())
    {
        Theme::BeginList(id, Width, 0, shown_rows, count);
        Theme::Placeholder("Nothing found");
        return Theme::EndList();
    }
    DrawList(id, rows.size(), shown_rows, [&](size_t i) { draw_row(rows[i]); }, count - rows.size());
}

// the next list. it would start where the last game's was
static void ScrollToTop() { ImGui::SetNextWindowScroll(ImVec2(0, 0)); }

static void DrawProblem(const Manager& m)
{
    if (!m.IsOff && !m.HasTooManyPatches)
        return;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Theme::Gap);
    Theme::SmallHint(m.IsOff ? "Mods disabled. See /kaihen/layeredfs/status.txt" : "Too many files in /kaihen/exefs_patches. Folder skipped.", Width, Theme::ErrorColor);
}

static std::string GetFolder(u64 id)
{
    char folder[64];
    snprintf(folder, sizeof(folder), "/kaihen/contents/%016lx/mods", (unsigned long)id);
    return folder;
}

// below a list
template<typename F> static void DrawFooter(const Manager& m, F&& draw)
{
    DrawProblem(m);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (Theme::RowHeight - Theme::ControlHeight) / 2);
    Theme::Footer(draw);
}

// for all of the mods
static void DrawModsFooter(const Manager& m)
{
    static constexpr float sets_width = 80, all_width = 160;
    const std::vector<ModSet>& sets = m.Game.Sets;
    const auto set = std::find_if(sets.begin(), sets.end(), Manager_IsSetOn);
    Theme::FooterHint(set != sets.end() ? ("Set: " + set->Name).c_str() : "No set in use", Width - sets_width - all_width - 2 * Theme::Gap);
    if (Theme::Button("Sets", ImVec2(sets_width, 0)))
    {
        g_Page = Page_Sets;
        Manager_ShowDetails("");
    }
    if (g_IsNewPage && g_LastPage == Page_Sets)
        ImGui::FocusItem();
    ImGui::SameLine(0, Theme::Gap);
    const bool are_off = CountOn(m.Game.Mods) == 0;
    ImGui::BeginDisabled(are_off && m.Game.AllOff.empty());
    if (Theme::Button(are_off && !m.Game.AllOff.empty() ? "Turn back on###all" : "Turn all off###all", ImVec2(all_width, 0)))
        are_off ? Manager_TurnBackOn() : Manager_TurnAllOff();
    ImGui::EndDisabled();
}

static void DrawMods(const Manager& m)
{
    const std::vector<Mod>& mods = m.Game.Mods;
    if (mods.empty())
    {
        Theme::EmptyList("Add mods as folders in", Width, GetFolder(m.Shown).c_str());
        return DrawProblem(m);
    }
    if (g_IsNewPage && g_LastPage == Page_Mods)
        ScrollToTop();
    DrawSearchedList(m, "mods", g_ModSearch, "Search mods", Width, [&](size_t i) { DrawMod(m, i, true); });
    DrawFooter(m, [&] { DrawModsFooter(m); });
}

static std::string GetFactsText(const Manager& m, const Mod& mod)
{
    const std::string files = std::to_string(mod.FileCount) + (mod.FileCount == 1 ? " file" : " files");
    std::string text = files + ", " + Theme::GetSizeText(mod.Size);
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
static Rival GetRival(const Manager& m, size_t index, size_t other)
{
    const std::vector<Mod>& mods = m.Game.Mods;
    const size_t common = CountCommon(mods[index].Files, mods[other].Files);
    if (!common)
        return {};
    // Used only has the files that no mod before it has
    auto [winner, rival] = std::minmax({ index, other });
    size_t used = CountCommon(m.Plans[winner].Used, mods[rival].Files);
    if (used == 0)
    {
        std::swap(winner, rival);
        used = CountCommon(m.Plans[winner].Used, mods[rival].Files);
    }
    return { other, common, winner, used };
}

// only once for each read, comparing the files of all mods is slow
static const std::vector<Rival>& GetRivals(const Manager& m, size_t index)
{
    if (m.Rivals)
        return *m.Rivals;
    auto& rivals = m.Rivals.emplace();
    const auto& mods = m.Game.Mods;
    for (size_t i = 0; i < mods.size(); i++)
    {
        if (i == index)
            continue;
        if (const Rival rival = GetRival(m, index, i); rival.Common)
            rivals.push_back(rival);
    }
    std::sort(rivals.begin(), rivals.end(), [&](const Rival& a, const Rival& b) { return ComesBefore(mods[a.Index].Name, mods[b.Index].Name); });
    return rivals;
}

static StateText GetRivalText(const Manager& m, size_t index, const Rival& rival)
{
    const auto [other, common, winner, used] = rival;
    const auto& mods = m.Game.Mods;
    std::string text;
    if (used == 0)
        text = common == 1 ? "neither mod's file is used" : "neither mod's files are used";
    else
        text = (used == common ? "" : std::to_string(used) + " of ") + std::to_string(common) + (common == 1 ? " file" : " files") + (used == 1 ? " comes from " : " come from ") + mods[winner].Name;
    if (!mods[index].IsWanted || !mods[other].IsWanted)
        return { Theme::DimColor, "If both are on, " + text };
    text[0] = ImToUpper(text[0]);
    return { used != 0 && winner == index ? Theme::GoodColor : Theme::BusyColor, text };
}

// a mod that has some of the same files. true if they should be swapped
static bool DrawRival(const Manager& m, size_t index, const Rival& rival)
{
    const std::vector<Mod>& mods = m.Game.Mods;
    const StateText state = GetRivalText(m, index, rival);
    bool swaps = false;
    Theme::Row({ mods[rival.Index].Name.c_str(), state.Text.c_str(), state.Color }, ButtonWidth, [&] { swaps = Theme::Button("Swap", ImVec2(ButtonWidth, 0)); });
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
    const std::string description = m.HasDetails ? ShortenToLines(m.Details.Description, 7) : "";

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::SetNextItemWidth(Width);
    DrawMod(m, index, false);
    ImGui::PopStyleVar();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8);
    if (!description.empty())
    {
        Theme::TextWrapped(Theme::TextColor, Width, "%s", description.c_str());
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8);
    }
    ImGui::PushFont(nullptr, Theme::SmallTextSize);
    const std::string facts = ShortenToLines(GetFactsText(m, mods[index]), 2);
    ImGui::PopFont();
    Theme::SmallHint(facts.c_str());
    Theme::SmallHint(((mods[index].IsByHand ? "Add mods as folders in " : "In ") + GetFolder(m.Shown)).c_str());
    if (m.Started.Id == m.Shown && !m.IsOff && R_SUCCEEDED(m.Started.Error))
        Theme::SmallHint(GetLoadedText(m.Started).c_str());
    const auto& rivals = GetRivals(m, index);
    if (rivals.empty())
        return;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Theme::Gap);
    ImGui::Text("Mods with the same files");
    if (g_IsNewPage)
        ScrollToTop();
    // after the list, it changes the order that the rows are drawn from
    size_t swapped = index;
    DrawList("rivals", rivals.size(), 3.5f, [&](size_t i)
    {
        if (DrawRival(m, index, rivals[i]))
            swapped = rivals[i].Index;
    });
    if (swapped != index)
        Manager_Swap(index, swapped);
}

static void DrawSetsFooter(const Manager& m)
{
    static constexpr float button_width = 228;
    Theme::FooterHint("A set turns on only the mods in it.", Width - button_width - Theme::Gap);
    const std::vector<ModSet>& sets = m.Game.Sets;
    ImGui::BeginDisabled(CountOn(m.Game.Mods) == 0 || std::any_of(sets.begin(), sets.end(), Manager_IsSetOn));
    if (Theme::Button("Save what's on now", ImVec2(button_width, 0)))
    {
        Manager_AddSet();
        g_HasLostFocus = true; // the button is off now
    }
    ImGui::EndDisabled();
}

static void DrawSets(const Manager& m)
{
    const std::vector<ModSet>& sets = m.Game.Sets;
    if (sets.empty())
        Theme::EmptyList("No sets yet", Width);
    else
    {
        if (g_IsNewPage && g_LastPage != Page_Sets)
            ScrollToTop();
        static size_t next = SIZE_MAX; // the delete button to go on with
        size_t deleted = SIZE_MAX;
        DrawList("sets", sets.size(), ShownRows, [&](size_t i)
        {
            if (DrawSet(m, i, i == next))
                deleted = i;
        });
        next = SIZE_MAX;
        if (deleted != SIZE_MAX)
        {
            Manager_RemoveSet(sets[deleted].Name);
            g_HasLostFocus = sets.empty();
            if (!sets.empty())
                next = std::min(deleted, sets.size() - 1);
        }
    }
    DrawFooter(m, [&] { DrawSetsFooter(m); });
}

static void DrawGamePage(const Manager& m)
{
    const std::vector<Mod>& mods = m.Game.Mods;
    const size_t index = std::find_if(mods.begin(), mods.end(), [&](const Mod& mod) { return mod.Name == m.DetailsOf; }) - mods.begin();
    const StateText state = GetGameText(m);
    const Theme::RowInfo title = { m.GameName.c_str(), state.Text.c_str(), state.Color };
    if (g_Page == Page_Details && index < mods.size())
    {
        if (Theme::Page(title, Width, [&] { DrawDetails(m, index); DrawProblem(m); }))
        {
            g_Page = Page_Mods;
            Manager_ShowDetails("");
        }
    }
    else if (g_Page == Page_Sets)
    {
        if (Theme::Page(title, Width, [&] { DrawSets(m); }))
            g_Page = Page_Mods;
    }
    else if (Theme::Page(title, Width, [&] { m.CanRead ? DrawMods(m) : DrawProblem(m); }, "All games"))
    {
        // the details that were about to open
        if (m.CanRead && !m.DetailsOf.empty() && !Manager_CanShowDetails())
            return Manager_ShowDetails("");
        Manager_Show(0);
    }
}

static void DrawGames(const Manager& m)
{
    if (m.Games.empty())
    {
        Theme::AlignFirstText();
        return Theme::Message("No mods yet", Width, "Start a game to see the folder for its mods");
    }
    static constexpr float search_width = 320;
    const float start = ImGui::GetCursorPosX();
    const bool has_search = m.Games.size() > Theme::SearchedRows;
    has_search ? ImGui::AlignTextToFramePadding() : Theme::AlignFirstText();
    ImGui::TextDisabled("Games with mods");
    if (has_search)
        ImGui::SameLine(start + Width - search_width);
    if (g_IsNewPage && std::none_of(m.Games.begin(), m.Games.end(), [](const GameEntry& game) { return game.Id == g_LastGame; }))
        ScrollToTop();
    DrawSearchedList(m, "games", g_GameSearch, "Search", search_width, [&](size_t i) { DrawGame(m.Games[i], m.GameNames[i].c_str(), m.IsOff); });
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
    // the list of games would have to wait until the game was read
    const bool is_first_page = m.Shown == 0 || !m.IsRead;
    if (Bundled::BeginListWindow("Mods", Width, ShownRows))
    {
        const auto is_shown = [&](const Mod& mod) { return mod.Name == m.DetailsOf; };
        if (g_Page == Page_Mods && Manager_CanShowDetails())
            g_Page = Page_Details;
        if (!m.IsRead || !m.CanRead || m.Shown != g_Shown || (g_Page == Page_Details && std::none_of(m.Game.Mods.begin(), m.Game.Mods.end(), is_shown)))
            g_Page = Page_Mods;
        ResetFocus(m);
        if (!m.IsRead)
        {
            Theme::AlignFirstText();
            Theme::Message("Reading the SD card...", Width);
        }
        else if (m.Shown != 0)
            DrawGamePage(m);
        else if (!m.CanRead)
        {
            Theme::AlignFirstText();
            Theme::Message("Can't read the mods", Width, "See /logs/nx2-imgui-mods.log", Theme::ErrorColor);
            DrawProblem(m);
        }
        else
        {
            DrawGames(m);
            DrawProblem(m);
        }
    }
    Bundled::EndWindow(is_first_page);
    Manager_Unlock();
}

int main()
{
    const Result rc = Manager_Start();
    if (R_FAILED(rc))
        return rc;
    OverlayInfo info = Bundled::Info(OwnName, "Mods", DrawMenu);
    info.OnOpenMenu = OpenMenu;
    return Overlay_Run(info);
}
