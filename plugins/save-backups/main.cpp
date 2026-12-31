// backs up saves when games are closed, and puts them back

#include "autosave.h"
#include "bundled.h"
#include "config.h"
#include "manager.h"
#include "nx2-imgui/notify.h"
#include "nx2-imgui/theme/search.h"
#include "nx2-imgui/theme/settings.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <stdio.h>
#include <strings.h>
#include <utility>

extern "C" { size_t __nx_heap_size = 0xA00000; } // for thousands of backups, if all are kept

static constexpr char  OwnName[] = "nx2-imgui-save-backups", Title[] = "Save Backups";
static constexpr char  SeeLog[] = "/logs/nx2-imgui-save-backups.log";
static constexpr float Width = 640, ShownRows = 6.5f; // half of one shows that there are more
static constexpr float SearchWidth = 320;
static constexpr float LabelWidth = 400;
static constexpr int   MaxLabelSize = 48; // in bytes
static constexpr int   Counts[] = { 5, 10, 20, 50, 0 };

enum Page
{
    Page_Games,
    Page_Backups, // of a game
    Page_Backup,
    Page_Settings,
    Page_Chosen, // the games that are backed up
};

struct StateText
{
    ImU32       Color;
    std::string Text;
};

// a backup in a list of all saves of a game
struct Row
{
    BackupPlace   Place;
    const Backup* What;
};

static Settings           g_Settings;
static AutoSave<Settings> g_Save(OwnName);
static Page               g_Page, g_LastPage;
static bool               g_IsNewPage, g_HasLostFocus; // what had it is gone
static u64                g_Game;
static BackupPlace        g_Backup;
static int                g_Target; // of those that it can be restored in
static Theme::Search      g_Search, g_ChosenSearch;

static bool StartsWithSameDay(const std::string& a, const std::string& b) { return a.compare(0, 10, b, 0, 10) == 0; }

// ---- texts

static std::string GetDayBefore(const std::string& time)
{
    int year = 0;
    unsigned month = 0, day = 0;
    if (sscanf(time.c_str(), "%d-%u-%u", &year, &month, &day) != 3)
        return "";
    const std::chrono::year_month_day before = std::chrono::sys_days(std::chrono::year(year) / month / day) - std::chrono::days(1);
    char text[48];
    snprintf(text, sizeof(text), "%04d-%02u-%02u", (int)before.year(), (unsigned)before.month(), (unsigned)before.day());
    return text;
}

// "Today, 19:05" for the name of a backup, or "today at 19:05" in a sentence
static std::string GetTimeText(const std::string& name, const std::string& now, bool is_in_sentence = false)
{
    static constexpr const char* months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    int year = 0, month = 0, day = 0, hour = 0, minute = 0;
    if (sscanf(name.c_str(), "%d-%d-%d %d.%d", &year, &month, &day, &hour, &minute) != 5 || month < 1 || month > 12)
        return name;
    std::string text;
    if (StartsWithSameDay(name, now))
        text = is_in_sentence ? "today" : "Today";
    else if (StartsWithSameDay(name, GetDayBefore(now)))
        text = is_in_sentence ? "yesterday" : "Yesterday";
    else
        text = std::string(months[month - 1]) + " " + std::to_string(day) + (name.compare(0, 4, now, 0, 4) == 0 ? "" : " " + std::to_string(year));
    char clock[32];
    snprintf(clock, sizeof(clock), is_in_sentence ? " at %02d:%02d" : ", %02d:%02d", hour, minute);
    return text + clock;
}

static std::string GetMinutesText(u32 minutes)
{
    const std::string rest = std::to_string(minutes % 60) + " min";
    return minutes < 60 ? rest : std::to_string(minutes / 60) + " h" + (minutes % 60 != 0 ? " " + rest : "");
}

static std::string GetCountText(size_t count) { return std::to_string(count) + (count == 1 ? " backup" : " backups"); }

static const char* GetUserText(const Backup& backup, const BackupPlace& place)
{
    return !backup.User.empty() ? backup.User.c_str() : place.Key.starts_with("shared") ? "All users" : "Unknown user";
}

// a game can have more than one save: of the installed one, in both editions, and in other titles
static std::string GetSaveText(u64 id, const std::string& tool, bool has_editions)
{
    return !tool.empty() ? tool : !has_editions ? "Installed game" : id >> 56 == 0x04 ? "Switch 2 edition" : "Switch 1 edition";
}

static std::string GetReasonText(const Backup& backup)
{
    switch (backup.Made)
    {
    case Reason_Closed:     return backup.Minutes == 0 ? "after playing" : "after playing for " + GetMinutesText(backup.Minutes);
    case Reason_Restoring:  return "before restoring another one";
    case Reason_Incomplete: return "maybe incomplete, before restoring another one";
    default:                return "made in this menu";
    }
}

static constexpr char IncompleteText[] = "Your save is incomplete. Restore a\nbackup before you start the game.";

static std::string GetLogText(const char* text) { return std::string(text) + " See\n" + SeeLog; }

static bool HasFailed(const Report& report) { return report.Result != Outcome_Done || report.Failed != 0; }

// a save was backed up, but another game is in the place of others
static bool IsPartial(const Report& report) { return report.Type == Task_Make && report.Result == Outcome_Done && report.Replaced != 0; }

// nothing went wrong, but the user has to switch games first
static bool NeedsSwitch(const Report& report)
{
    return report.Type == Task_Make && (report.Result == Outcome_Replaced || report.Result == Outcome_NotInPlace || IsPartial(report));
}

// in notifications, and with a name in the list of games
static const char* GetShortText(const Report& report)
{
    if (report.Type == Task_MakeAll)
        return HasFailed(report) ? "Not all saves backed up" : "All saves backed up";
    if (IsPartial(report))
        return "Not all saves backed up";
    const bool restores = report.Type == Task_Restore;
    switch (report.Result)
    {
    case Outcome_Done:       return restores ? "Backup restored" : "Save backed up";
    case Outcome_Same:       return "Nothing has changed";
    case Outcome_Incomplete: return "Save incomplete";
    case Outcome_Replaced:   return restores ? "Backup not restored" : "Another game is in its place";
    case Outcome_NotInPlace: return restores ? "Backup not restored" : "This game isn't in place";
    default:                 return restores ? "Backup not restored" : "Save not backed up";
    }
}

// what the last button did, for the footer
static StateText GetReportText(const Report& report, const std::string& now)
{
    const bool restores = report.Type == Task_Restore;
    const auto good = [](std::string text) { return StateText{ Theme::GoodColor, std::move(text) }; };
    const auto bad = [](std::string text) { return StateText{ Theme::ErrorColor, std::move(text) }; };
    if (report.Type == Task_Edit || report.Type == Task_Delete)
        return bad(GetLogText(report.Type == Task_Edit ? "Can't change this backup." : "Can't delete all of this backup."));
    if (report.Type == Task_MakeAll && report.Result != Outcome_CardFull)
    {
        if (report.Failed != 0 || report.Result != Outcome_Done)
            return bad(GetLogText(report.Result != Outcome_Done ? "Can't read the saves." : (std::to_string(report.Failed) + (report.Failed == 1 ? " save" : " saves") + " can't be backed up.").c_str()));
        const std::string rest = report.Skipped != 0 ? "\nClose your game to back it up too." : report.Replaced == 1 ? "\nAnother game is in place of one save." : report.Replaced != 0 ? "\nOther games are in place of some saves." : "";
        return report.Done == 0 ? StateText{ Theme::DimColor, "Nothing new to back up." + rest } : good(std::to_string(report.Done) + (report.Done == 1 ? " save" : " saves") + " backed up." + rest);
    }
    if (IsPartial(report))
        return { Theme::BusyColor, "Only some saves could be backed up.\nSwitch to this game first for the rest." };
    switch (report.Result)
    {
    case Outcome_Done:
        if (!report.OldSave.empty())
            return good("Backup restored. Your old save is in\nthe backup from " + GetTimeText(report.OldSave, now, true) + ".");
        return good(restores ? "Backup restored." : "Save backed up.");
    case Outcome_Same:       return { Theme::DimColor, restores ? "Your save is the same as this backup." : "There's a backup of this save already." };
    case Outcome_NoSave:     return { Theme::BusyColor, restores ? "There's no save to replace. Start the\ngame once, then try again." : "This game has no save yet." };
    case Outcome_Stopped:    return { Theme::BusyColor, "Stopped, because the game was started." };
    case Outcome_InUse:      return bad("Something else is using this save.\nTry again.");
    case Outcome_CardFull:   return bad(restores ? "The SD card is full, so your save can't\nbe backed up first. Nothing changed." : "The SD card is full.");
    case Outcome_Changed:    return bad("Files of this backup were changed or\nare missing. Your save is as it was.");
    case Outcome_Incomplete: return { Theme::ErrorColor, IncompleteText };
    case Outcome_Replaced:   return { Theme::BusyColor, "Another game is in its place now.\nSwitch to this one first." };
    case Outcome_NotInPlace: return { Theme::BusyColor, "This game isn't in place now.\nSwitch to it first." };
    case Outcome_Unclear:    return bad("Can't tell which game has this save.\nFinish the switch in its tool first.");
    default:                 return bad(GetLogText(restores ? "Can't restore this backup." : "Can't back up this save."));
    }
}

static std::string GetWorkingText(const Manager& m)
{
    const std::string what = m.Working == Task_Restore ? "Restoring" : m.Working == Task_Delete ? "Deleting" : "Backing up";
    if (m.StepCount != 0)
        return what + " " + std::to_string(m.Step) + " of " + std::to_string(m.StepCount) + "...\n" + m.WorkingOn;
    return what + "..." + (m.WorkingOn.empty() ? "" : "\n" + m.WorkingOn);
}

static std::atomic<bool> g_IsOverlayOld; // it can't show notifications

// id is the game of the page, or 0
static StateText GetFooterText(const Manager& m, u64 id, StateText otherwise)
{
    if (m.Working != Task_None && m.Working != Task_Edit)
        return { Theme::BusyColor, GetWorkingText(m) };
    // the page of the game says more
    if (id == 0 && !m.Last.Game.empty())
        return { GetReportText(m.Last, m.Now).Color, GetShortText(m.Last) + ("\n" + m.Last.Game) };
    if (m.Last.Type != Task_None && (id == 0 || IsSameGame(m.Last.Id, id)))
        return GetReportText(m.Last, m.Now);
    if (!m.CanRead)
        return { Theme::ErrorColor, GetLogText("Can't read all backups.") };
    if (id == 0 && g_IsOverlayOld)
        return { Theme::BusyColor, "Messages after a game was closed\nneed nx2-imgui 0.13.0 or later." };
    return otherwise;
}

// ---- lists

static const GameBackups* FindGame(const Manager& m, u64 id)
{
    const auto game = std::find_if(m.Games.begin(), m.Games.end(), [&](const GameBackups& game) { return IsSameGame(game.Id, id); });
    return game != m.Games.end() ? &*game : nullptr;
}

static bool IsPlayed(const Manager& m, u64 id) { return m.Playing != 0 && IsSameGame(m.Playing, id); }

static std::string GetName(const Manager& m, u64 id)
{
    const GameBackups* game = FindGame(m, id);
    return game != nullptr ? Manager_GetName(*game) : m.RunningName;
}

static bool IsIncomplete(const GameBackups& game)
{
    return std::any_of(game.Saves.begin(), game.Saves.end(), [](const SaveBackups& save) { return save.IsIncomplete; });
}

// a save can be incomplete before it has a backup, so this doesn't only look at those
static std::string GetTool(const Manager& m, const SaveBackups& save)
{
    if (!save.Backups.empty())
        return save.Backups[0].Tool;
    const auto target = std::find_if(m.Targets.begin(), m.Targets.end(), [&](const Target& target) { return target.Place == SavePlace{ save.Id, save.Key }; });
    return target != m.Targets.end() ? target->Tool : GetUserKey(save.Key) != save.Key ? "another title" : "";
}

// "Save incomplete, ", and which one if there are more
static std::string GetIncompleteText(const Manager& m, const GameBackups& game)
{
    if (game.Saves.size() < 2)
        return "Save incomplete, ";
    const SaveBackups& save = *std::find_if(game.Saves.begin(), game.Saves.end(), [](const SaveBackups& save) { return save.IsIncomplete; });
    std::string user;
    bool has_users = false, has_editions = false;
    for (const SaveBackups& other : game.Saves)
    {
        const bool is_same_user = GetUserKey(other.Key) == GetUserKey(save.Key);
        has_users |= !is_same_user;
        has_editions |= other.Id != save.Id && GetUserKey(other.Key) == other.Key;
        if (is_same_user && !other.Backups.empty())
            user = GetUserText(other.Backups[0], { other.Id, other.Key, "" });
    }
    return "Save incomplete (" + (has_users && !user.empty() ? user + ", " : "") + GetSaveText(save.Id, GetTool(m, save), has_editions) + "), ";
}

// the newest one first
static std::vector<Row> GetRows(const GameBackups* game)
{
    std::vector<Row> rows;
    if (game == nullptr)
        return rows;
    for (const SaveBackups& save : game->Saves)
        for (const Backup& backup : save.Backups)
            rows.push_back({ { save.Id, save.Key, backup.Name }, &backup });
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.What->Name > b.What->Name; });
    return rows;
}

static u64 GetSize(const std::vector<Row>& rows)
{
    u64 size = 0;
    for (const Row& row : rows)
        size += row.What->What.Size;
    return size;
}

struct ListedGame
{
    u64         Id;
    std::string Name, Newest, Played; // the names of its newest backup, and of the newest one that wasn't made in this menu. or empty
    size_t      Count;
    bool        IsIncomplete;
};

static std::vector<ListedGame> GetGames(const Manager& m)
{
    std::vector<ListedGame> games;
    for (const GameBackups& game : m.Games)
    {
        ListedGame& listed = games.emplace_back(ListedGame{ .Id = game.Id, .Name = Manager_GetName(game), .IsIncomplete = IsIncomplete(game) });
        for (const SaveBackups& save : game.Saves)
        {
            if (save.Backups.empty())
                continue;
            listed.Count += save.Backups.size();
            listed.Newest = std::max(listed.Newest, save.Backups.front().Name);
            const auto played = std::find_if(save.Backups.begin(), save.Backups.end(), [](const Backup& backup) { return backup.Made != Reason_Asked; });
            if (played != save.Backups.end())
                listed.Played = std::max(listed.Played, played->Name);
        }
    }
    if (m.Playing != 0 && FindGame(m, m.Playing) == nullptr)
        games.push_back({ .Id = m.Playing, .Name = m.RunningName });
    return games;
}

static bool HasEarlierName(const ListedGame& a, const ListedGame& b) { return strcasecmp(a.Name.c_str(), b.Name.c_str()) < 0; }

// the running one, then those that were played last, and the others by name. after "Back up all", the time says nothing
static void SortGames(const Manager& m, std::vector<ListedGame>* games)
{
    const auto is_running = [&](const ListedGame& game) { return IsPlayed(m, game.Id); };
    std::sort(games->begin(), games->end(), [&](const ListedGame& a, const ListedGame& b)
    {
        if (is_running(a) != is_running(b))
            return is_running(a);
        return a.Played != b.Played ? a.Played > b.Played : HasEarlierName(a, b);
    });
}

// call it after an item. what was pressed to leave a page has the focus again when it comes back
static void KeepPlace(bool is_last)
{
    if (g_IsNewPage && is_last)
        ImGui::FocusItem();
}

template<typename F> static void DrawList(const char* id, size_t count, F&& draw_row, float shown_rows = ShownRows, size_t hidden_count = 0)
{
    Theme::BeginList(id, Width, count, shown_rows, hidden_count);
    for (size_t i = 0; i < count; i++)
        draw_row(i);
    if (count == 0)
        Theme::Placeholder("Nothing found");
    Theme::EndList();
}

template<typename F> static void DrawGameList(std::vector<ListedGame> games, Theme::Search* search, float search_width, float shown_rows, F&& draw_row)
{
    const size_t count = games.size();
    if (count > Theme::SearchedRows)
    {
        Theme::SearchField("Search", search, search_width);
        std::erase_if(games, [&](const ListedGame& game) { return !search->Matches(game.Name.c_str()); });
    }
    DrawList("games", games.size(), [&](size_t i)
    {
        ImGui::PushID((const void*)games[i].Id);
        draw_row(games[i]);
        ImGui::PopID();
    }, shown_rows, count - games.size());
}

template<typename F> static void DrawFooter(const StateText& text, float buttons_width, F&& draw)
{
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (Theme::RowHeight - Theme::ControlHeight) / 2);
    Theme::Footer([&]
    {
        Theme::FooterHint(text.Text.c_str(), Width - buttons_width - Theme::Gap, text.Color);
        draw();
    });
}

// ---- pages

static void DrawGames(const Manager& m)
{
    static constexpr float all_width = 148, settings_width = 112;
    static u64 last_game;
    std::vector<ListedGame> games = GetGames(m);
    SortGames(m, &games);
    const float start = ImGui::GetCursorPosX();
    const bool has_search = games.size() > Theme::SearchedRows;
    has_search ? ImGui::AlignTextToFramePadding() : Theme::AlignFirstText();
    ImGui::TextDisabled("Games with backups");
    if (has_search)
        ImGui::SameLine(start + Width - SearchWidth);
    if (games.empty())
        Theme::EmptyList("No backups yet", Width, g_Settings.BacksUp ? "Close a game, or back up all of them now" : "Back up all of your games now");
    else
        DrawGameList(games, &g_Search, SearchWidth, ShownRows, [&](const ListedGame& game)
        {
            const bool is_running = IsPlayed(m, game.Id);
            const std::string count = game.Count == 0 ? "no backups yet" : GetCountText(game.Count) + ", last " + GetTimeText(game.Newest, m.Now, true);
            const std::string text = is_running ? "Playing, " + count : game.IsIncomplete ? "Save incomplete, " + count : count;
            if (Theme::RowLink({ .Name = game.Name.c_str(), .Text = text.c_str(), .Color = is_running ? Theme::GoodColor : game.IsIncomplete ? Theme::ErrorColor : Theme::DimColor, .HasDot = is_running, .Id = "" }))
            {
                g_Game = last_game = game.Id;
                g_Page = Page_Backups;
            }
            KeepPlace(g_LastPage == Page_Backups && game.Id == last_game);
        });
    const StateText hint = { Theme::DimColor, games.empty() ? "" : g_Settings.BacksUp ? "A backup is made when you close a game." : "Backups are only made in this menu." };
    DrawFooter(GetFooterText(m, 0, hint), all_width + settings_width + Theme::Gap, [&]
    {
        ImGui::BeginDisabled(m.Working != Task_None);
        if (Theme::Button("Back up all", ImVec2(all_width, 0)))
            Manager_MakeAll();
        ImGui::EndDisabled();
        ImGui::SameLine(0, Theme::Gap);
        if (Theme::Button("Settings", ImVec2(settings_width, 0)))
            g_Page = Page_Settings;
        KeepPlace(g_LastPage == Page_Settings);
    });
}

// a game in the place of the save, or why else it isn't there. empty if it is, or if only trying it can tell
static std::string GetMissingText(const Manager& m, const SavePlace& place)
{
    const auto is_wanted = [&](const SavePlace& other) { return IsSameGame(other.Id, place.Id) && GetUserKey(other.Key) == GetUserKey(place.Key); };
    if (std::any_of(m.Targets.begin(), m.Targets.end(), [&](const Target& target) { return is_wanted(target.Place); }))
        return "";
    const auto replaced = std::find_if(m.Replaced.begin(), m.Replaced.end(), [&](const ReplacedSave& replaced) { return is_wanted(replaced.Place); });
    if (replaced != m.Replaced.end())
        return "In its place now: " + replaced->Game;
    return m.IsClear && GetUserKey(place.Key) != place.Key ? "This game isn't in place now." : "";
}

// the same for all saves of a game. if only one user's save is missing, it says whose
static std::string GetMissingText(const Manager& m, const GameBackups* game, u64 id)
{
    std::vector<const ReplacedSave*> replaced;
    for (const ReplacedSave& save : m.Replaced)
        if (IsSameGame(save.Place.Id, id))
            replaced.push_back(&save);
    if (!replaced.empty())
    {
        const auto is_other = [&](const SavePlace& place) { return IsSameGame(place.Id, id) && GetUserKey(place.Key) != replaced[0]->Place.Key; };
        const bool has_others = std::any_of(m.Targets.begin(), m.Targets.end(), [&](const Target& target) { return is_other(target.Place); })
            || (game != nullptr && std::any_of(game->Saves.begin(), game->Saves.end(), [&](const SaveBackups& save) { return is_other({ save.Id, save.Key }); }));
        return "In its place now" + (replaced.size() == 1 && has_others && !replaced[0]->User.empty() ? " for " + replaced[0]->User : "") + ": " + replaced[0]->Game;
    }
    if (game == nullptr || std::any_of(m.Targets.begin(), m.Targets.end(), [&](const Target& target) { return IsSameGame(target.Place.Id, id); }))
        return "";
    const auto save = std::find_if(game->Saves.begin(), game->Saves.end(), [](const SaveBackups& save) { return GetUserKey(save.Key) != save.Key; });
    return save != game->Saves.end() ? GetMissingText(m, { save->Id, save->Key }) : "";
}

static void DrawBackups(const Manager& m)
{
    static constexpr float button_width = 150;
    static BackupPlace last_backup;
    const GameBackups* game = FindGame(m, g_Game);
    const std::vector<Row> rows = GetRows(game);
    const auto differ = [&](auto&& get) { return std::any_of(rows.begin(), rows.end(), [&](const Row& row) { return get(row) != get(rows[0]); }); };
    const bool is_running = Manager_IsRunning(g_Game), has_users = differ([](const Row& row) { return GetUserKey(row.Place.Key); });
    const bool has_editions = std::any_of(rows.begin(), rows.end(), [&](const Row& row) { return row.What->Tool.empty() && std::any_of(rows.begin(), rows.end(), [&](const Row& other) { return other.What->Tool.empty() && other.Place.Id != row.Place.Id; }); });
    const bool has_tools = has_editions || differ([](const Row& row) { return std::string_view(row.What->Tool); });
    const bool is_incomplete = game != nullptr && IsIncomplete(*game);
    const std::string name = GetName(m, g_Game), text = rows.empty() ? "No backups yet" : (is_incomplete ? GetIncompleteText(m, *game) : "") + GetCountText(rows.size()) + ", " + Theme::GetSizeText(GetSize(rows));
    const bool goes_back = Theme::Page({ name.c_str(), text.c_str(), is_incomplete ? Theme::ErrorColor : Theme::DimColor }, Width, [&]
    {
        if (rows.empty())
            Theme::EmptyList("No backups yet", Width);
        else
            DrawList("backups", rows.size(), [&](size_t i)
            {
                const Backup& backup = *rows[i].What;
                const std::string title = !backup.Label.empty() ? backup.Label : GetTimeText(backup.Name, m.Now);
                std::string text = (!backup.Label.empty() ? GetTimeText(backup.Name, m.Now, true) + ", " : "") + GetReasonText(backup) + (backup.IsKept ? ", kept" : "");
                if (has_tools)
                    text = GetSaveText(rows[i].Place.Id, backup.Tool, has_editions) + ", " + text;
                if (has_users)
                    text = std::string(GetUserText(backup, rows[i].Place)) + ", " + text;
                text[0] = ImToUpper(text[0]);
                const std::string id = std::to_string(rows[i].Place.Id) + rows[i].Place.Key + rows[i].Place.Name;
                if (Theme::RowLink({ .Name = title.c_str(), .Text = text.c_str(), .Color = backup.IsKept ? Theme::AccentColor : Theme::DimColor, .Id = id.c_str() }))
                {
                    g_Backup = last_backup = rows[i].Place;
                    Manager_Dismiss();
                    g_Page = Page_Backup;
                }
                KeepPlace(g_LastPage == Page_Backup && rows[i].Place == last_backup);
            });
        const std::string missing = GetMissingText(m, game, g_Game);
        StateText hint = { Theme::DimColor, rows.empty() ? "" : "Choose a backup to restore it." };
        // closing another game that is in its place isn't enough
        if (is_running && (missing.empty() || IsPlayed(m, g_Game)))
            hint = { Theme::BusyColor, "Close the game to back it up now." };
        else if (is_incomplete)
            hint = { Theme::ErrorColor, IncompleteText };
        else if (!missing.empty())
            hint = { Theme::BusyColor, missing + "\nSwitch to this game first to back it up." };
        DrawFooter(GetFooterText(m, g_Game, hint), button_width, [&]
        {
            ImGui::BeginDisabled(is_running || m.Working != Task_None);
            if (Theme::Button("Back up now", ImVec2(button_width, 0)))
                Manager_Make(g_Game);
            ImGui::EndDisabled();
        });
    });
    if (goes_back)
    {
        g_Page = Page_Games;
        Manager_Dismiss();
    }
}

// the saves of the same game and user, the one it is from first. if there is none, trying it says why
static std::vector<Target> GetTargets(const Manager& m, const BackupPlace& place, const std::string& tool)
{
    std::vector<Target> targets;
    for (const Target& target : m.Targets)
        if (IsSameGame(target.Place.Id, place.Id) && GetUserKey(target.Place.Key) == GetUserKey(place.Key))
            targets.insert(target.Place == SavePlace{ place.Id, place.Key } ? targets.begin() : targets.end(), target);
    if (targets.empty())
        targets.push_back({ { place.Id, place.Key }, tool });
    return targets;
}

static bool IsIncomplete(const Manager& m, const SavePlace& place)
{
    const GameBackups* game = FindGame(m, place.Id);
    return game != nullptr && std::any_of(game->Saves.begin(), game->Saves.end(), [&](const SaveBackups& save) { return save.IsIncomplete && save.Id == place.Id && save.Key == place.Key; });
}

// the one that needs it, or else the one that the backup is from
static int GetFirstTarget(const Manager& m, const std::vector<Target>& targets)
{
    const auto target = std::find_if(targets.begin(), targets.end(), [&](const Target& target) { return IsIncomplete(m, target.Place); });
    return target != targets.end() ? target - targets.begin() : 0;
}

// not of a game in their place, as the tool has put their own save aside then
static bool CanStartKaihen(const Target& target)
{
    static constexpr u64 ids[] =
    {
        0x0100EE5021C9E000, 0x010042D022AEA000, // seedsow lullaby, and its demo
        0x0100C9100B06A000, 0x0100B4B00F9F6000, // smilebasic 4, and its demo
        0x0100C3601518C000,                     // civilization vii
        0x0100D71004694000,                     // minecraft
        0x0100C0501396E000,                     // jinki: resurrection
        0x0100CD801CE5E000,                     // balatro
    };
    return target.Tool.empty() && std::any_of(std::begin(ids), std::end(ids), [&](u64 id) { return IsSameGame(id, target.Place.Id); });
}

static void DrawRestoreDialog(const Manager& m, const std::string& label, const std::string& tool)
{
    static constexpr float width = 420;
    if (!Theme::BeginDialog("Restore this backup?"))
        return;
    const std::vector<Target> targets = GetTargets(m, g_Backup, tool);
    g_Target = std::min(g_Target, (int)targets.size() - 1);
    const std::string time = GetTimeText(g_Backup.Name, m.Now, true), target = label.empty() ? time : '"' + label + "\" from " + time;
    Theme::TextWrapped(Theme::TextColor, width, "Your save goes back to %s. The one you have now is backed up first, unless it already is.", target.c_str());
    ImGui::Spacing();
    const auto get_name = [&](int i)
    {
        const bool has_editions = std::any_of(targets.begin(), targets.end(), [&](const Target& other) { return other.Tool.empty() && other.Place.Id != targets[i].Place.Id; });
        return GetSaveText(targets[i].Place.Id, targets[i].Tool, has_editions) + (IsIncomplete(m, targets[i].Place) ? " (incomplete)" : "");
    };
    if (targets.size() > 1)
    {
        Theme::Settings rows(width);
        rows.Choice("Save to replace", &g_Target, targets.size(), get_name);
    }
    else if (targets[0].Place != SavePlace{ g_Backup.Id, g_Backup.Key })
    {
        Theme::TextWrapped(Theme::BusyColor, width, "This replaces another save of the game: %s.", get_name(0).c_str());
        ImGui::Spacing();
    }
    if (CanStartKaihen(targets[g_Target]))
    {
        Theme::TextWrapped(Theme::BusyColor, width, "Do you start kaiHEN with the save of this game? If this backup is from before you set that up, kaiHEN won't start anymore.");
        ImGui::Spacing();
    }
    const ImVec2 size((width - Theme::Gap) / 2, 0);
    ImGui::BeginDisabled(Manager_IsRunning(g_Backup.Id) || m.Working != Task_None);
    if (Theme::MainButton("Restore", size))
    {
        Manager_Restore(g_Backup, targets[g_Target].Place);
        g_Page = Page_Backups;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (Theme::BackButton("Cancel", size))
        ImGui::CloseCurrentPopup();
    if (ImGui::IsWindowAppearing())
        ImGui::SetItemDefaultFocus();
    Theme::EndDialog();
}

static void DrawLabel(Theme::Settings& rows, const Backup& backup)
{
    char text[MaxLabelSize];
    snprintf(text, sizeof(text), "%s", backup.Label.c_str());
    if (!rows.Field("Name", LabelWidth, [&](const char* id) { return ImGui::InputTextWithHint(id, "Add a name", text, sizeof(text), ImGuiInputTextFlags_EnterReturnsTrue); }))
        return;
    const std::string label(Config::Trim(text));
    // who names one doesn't expect that it's deleted later
    if (label != backup.Label)
        Manager_Edit(g_Backup, label, backup.IsKept || (backup.Label.empty() && !label.empty()));
}

static void DrawBackup(const Manager& m)
{
    const Backup backup = *Backups_Find(m.Games, g_Backup); // its name can change below
    const bool is_running = Manager_IsRunning(g_Backup.Id);
    const std::string name = GetName(m, g_Backup.Id), time = GetTimeText(backup.Name, m.Now);
    const std::string title = backup.Label.empty() ? time : backup.Label, text = backup.Label.empty() ? name : time + ", " + name;
    const std::string missing = GetMissingText(m, { g_Backup.Id, g_Backup.Key });
    bool is_deleted = false;
    const bool goes_back = Theme::Page({ title.c_str(), text.c_str() }, Width, [&]
    {
        {
            Theme::Settings rows(Width);
            DrawLabel(rows, backup);
            std::string made = GetReasonText(backup);
            made[0] = ImToUpper(made[0]);
            rows.Text("Made", made.c_str());
            rows.Text("User", GetUserText(backup, g_Backup));
            if (!backup.Tool.empty())
                rows.Text("Played in", backup.Tool.c_str());
            rows.Text("Size", Theme::GetSizeText(backup.What.Size).c_str());
            if (rows.Switch("Keep this backup", backup.IsKept, "It isn't deleted when there are too many"))
                Manager_Edit(g_Backup, backup.Label, !backup.IsKept);
        }
        ImGui::Spacing();
        const ImVec2 size((Width - Theme::Gap) / 2, 0);
        ImGui::BeginDisabled(is_running || !missing.empty() || m.Working != Task_None);
        if (Theme::MainButton("Restore", size))
        {
            g_Target = GetFirstTarget(m, GetTargets(m, g_Backup, backup.Tool));
            ImGui::OpenPopup("Restore this backup?");
        }
        KeepPlace(true); // or a would turn the switch off
        ImGui::EndDisabled();
        DrawRestoreDialog(m, backup.Label, backup.Tool);
        ImGui::SameLine();
        is_deleted = Theme::ConfirmButton("Delete", size);
        StateText hint;
        if (is_running && (missing.empty() || IsPlayed(m, g_Backup.Id)))
            hint = { Theme::BusyColor, "Close the game to restore a backup." };
        else if (!missing.empty())
            hint = { Theme::BusyColor, missing + "\nSwitch to this game first to restore this backup." };
        else if (IsIncomplete(*FindGame(m, g_Backup.Id)))
            hint = { Theme::ErrorColor, IncompleteText };
        const StateText text = GetFooterText(m, g_Backup.Id, hint);
        if (!text.Text.empty())
            Theme::Footer([&] { Theme::FooterHint(text.Text.c_str(), Width, text.Color); });
    });
    if (goes_back || is_deleted)
        g_Page = Page_Backups;
    if (!is_deleted)
        return;
    Manager_Delete(g_Backup);
    if (FindGame(m, g_Backup.Id) != nullptr)
        return;
    // it was the last one, so the game isn't in the list anymore
    g_Page = Page_Games;
    g_Search = {};
}

static void DrawSettings(const Manager& m)
{
    const bool goes_back = Theme::Page({ "Settings" }, Width, [&]
    {
        {
            Theme::Settings rows(Width);
            rows.Switch("Back up when a game closes", &g_Settings.BacksUp);
            // another number can only come from config.ini
            int index = (int)(std::find(std::begin(Counts), std::end(Counts), g_Settings.Count) - std::begin(Counts));
            const auto get_name = [&](int i) { return i == IM_COUNTOF(Counts) ? std::to_string(g_Settings.Count) : Counts[i] == 0 ? "All" : std::to_string(Counts[i]); };
            if (rows.Choice("Backups to keep", &index, std::max(index + 1, IM_COUNTOF(Counts)), get_name, "For each save. The oldest ones are deleted") && index < IM_COUNTOF(Counts))
                g_Settings.Count = Counts[index];
            ImGui::BeginDisabled(!g_Settings.BacksUp);
            rows.Switch("Show when a backup is done", &g_Settings.ShowsMessages);
            ImGui::EndDisabled();
            const std::string chosen = g_Settings.LeftOut.empty() ? "All" : "All but " + std::to_string(g_Settings.LeftOut.size());
            if (rows.Link("Games to back up", chosen.c_str()))
            {
                g_Page = Page_Chosen;
                g_ChosenSearch = {};
            }
            KeepPlace(g_LastPage == Page_Chosen);
            u64 size = 0;
            for (const GameBackups& game : m.Games)
                for (const SaveBackups& save : game.Saves)
                    for (const Backup& backup : save.Backups)
                        size += backup.What.Size;
            rows.Text("Space in use", Theme::GetSizeText(size).c_str());
        }
        StateText text = { Theme::DimColor, "Backups are in /config/nx2-imgui-save-backups." };
        if (const std::string error = g_Save.GetError(); !error.empty())
            text = { Theme::ErrorColor, error };
        Theme::Footer([&] { Theme::FooterHint(text.Text.c_str(), Width, text.Color); });
    });
    if (goes_back)
        g_Page = Page_Games;
}

static void DrawChosen(const Manager& m)
{
    std::vector<ListedGame> games = GetGames(m);
    std::sort(games.begin(), games.end(), HasEarlierName);
    const bool goes_back = Theme::Page({ "Games to back up", "You can still back up the others on their own page" }, Width, [&]
    {
        if (games.empty())
            return Theme::EmptyList("No games yet", Width);
        DrawGameList(games, &g_ChosenSearch, Width, ShownRows - 1, [&](const ListedGame& game)
        {
            const bool is_left_out = g_Settings.IsLeftOut(game.Id);
            if (Theme::RowSwitch({ .Name = game.Name.c_str(), .Id = "" }, !is_left_out))
                g_Settings.SetLeftOut(game.Id, !is_left_out);
        });
    });
    if (goes_back)
        g_Page = Page_Settings;
}

// or it would stay at a button that is gone
static void ResetFocus()
{
    static Page page;
    g_LastPage = page;
    g_IsNewPage = std::exchange(g_HasLostFocus, false) || page != g_Page;
    page = g_Page;
    if (!g_IsNewPage)
        return;
    Bundled::FocusFirstItem();
}

static void DrawMenu()
{
    const Manager& m = Manager_Lock();
    const Settings before = g_Settings;
    const bool is_first_page = g_Page == Page_Games;
    if (Bundled::BeginListWindow(Title, Width, ShownRows))
    {
        if (g_Page == Page_Backup && Backups_Find(m.Games, g_Backup) == nullptr)
            g_Page = Page_Backups;
        ResetFocus();
        if (!m.IsRead)
        {
            Theme::AlignFirstText();
            Theme::Message("Reading the SD card...", Width);
            g_HasLostFocus = true;
        }
        else
            switch (g_Page)
            {
            case Page_Games:    DrawGames(m); break;
            case Page_Backups:  DrawBackups(m); break;
            case Page_Backup:   DrawBackup(m); break;
            case Page_Settings: DrawSettings(m); break;
            case Page_Chosen:   DrawChosen(m); break;
            }
        g_Save.Update(g_Settings, before);
    }
    Bundled::EndWindow(is_first_page);
    Manager_Unlock();
    if (g_Settings != before)
        Manager_Set(g_Settings);
}

// what happened without the menu. on the manager's thread
static bool ShowReport(const Report& report)
{
    static Result last;
    const OverlayNotificationType type = NeedsSwitch(report) ? OverlayNotification_Warning : HasFailed(report) ? OverlayNotification_Error : OverlayNotification_Good;
    const Result rc = Overlay_Notify({ .Title = GetShortText(report), .Text = report.Game.c_str(), .Type = type });
    if (R_FAILED(rc) && rc != last)
        Overlay_Log("can't show \"%s\": 0x%x", GetShortText(report), rc);
    last = rc;
    g_IsOverlayOld = rc == MAKERESULT(Module_Libnx, LibnxError_BadInput);
    return R_SUCCEEDED(rc);
}

static void OpenMenu()
{
    Manager_Open();
    g_Search = {};
    g_Page = Page_Games;
    g_HasLostFocus = true;
}

static void CloseMenu()
{
    Manager_Close();
    g_Save.Save(g_Settings);
}

static void Start()
{
    g_Save.Load<0x4000>(g_Settings); // with space for a few hundred games that are left out
    // or a mistake in config.ini could delete backups
    if (!g_Save.CanSave())
        g_Settings.Count = 0;
    Manager_Set(g_Settings);
    if (const Result rc = Manager_Start(ShowReport); R_FAILED(rc))
        Overlay_Log("can't start the thread: 0x%x", rc);
}

static TaskType GetWorking()
{
    const TaskType working = Manager_Lock().Working;
    Manager_Unlock();
    return working;
}

static const char* Describe()
{
    const TaskType working = GetWorking();
    return working == Task_Restore ? "Restoring" : working != Task_None ? "Backing up" : g_Settings.BacksUp ? "On" : "Off";
}

int main()
{
    OverlayInfo info = Bundled::Info(OwnName, Title, DrawMenu);
    info.OnOpenMenu = OpenMenu;
    info.OnCloseMenu = CloseMenu;
    info.OnDescribe = Describe;
    info.OnGetDot = [] { return GetWorking() != Task_None ? OverlayDot_Busy : g_Settings.BacksUp ? OverlayDot_Good : OverlayDot_None; };
    info.OnStart = Start;
    info.OnStop = Manager_Stop;
    return Overlay_Run(info);
}
