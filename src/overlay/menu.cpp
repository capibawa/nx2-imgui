#include "menu.h"
#include "nx2-imgui/theme.h"
#include "updater.h"
#include <algorithm>
#include <strings.h>
#include <utility>
#include <vector>

static constexpr float Width = 480, ButtonWidth = 104, ListButtonHeight = 44, ShownButtons = 9.5f; // half of one shows that there are more
// in the middle, its buttons would move with each step. a list of 5 starts here too
static constexpr float UpdatesTop = 166;

// the button of a plugin that needs a newer version
static constexpr ImU32 RefusedColor = IM_COL32(74, 60, 36, 255), RefusedHoveredColor = IM_COL32(94, 76, 46, 255), RefusedActiveColor = IM_COL32(60, 48, 29, 255);

static bool g_ShowsUpdates;
static bool g_IsNewPage; // the highlight is still where it was on the other one
static bool g_WasUpdates; // the last one, so the version gets the highlight back
static bool g_WasOpened; // or the page of a refused plugin was closed
static LinkConnect g_Refused; // the plugin whose page is open, or no version
static std::string g_LastPlugin; // that was chosen. it gets the highlight back the next time

static std::string GetPercent(const Updater& u) { return std::to_string(std::min<size_t>(u.Received * 100 / u.Size, 100)) + "%"; }

// with space for a highlight
static void DrawLineAbove()
{
    Separator();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);
}

// a button with a text on the right, and an arrow if it opens a menu
static bool DrawListButton(const char* title, const char* text, ImU32 text_color, float width, bool has_arrow = true)
{
    const bool chosen = ImGui::Button(title, ImVec2(width, ListButtonHeight)) && !WasDragged();
    DragList();
    const float size = ImGui::GetFontSize();
    const ImVec2 start = ImGui::GetItemRectMin(), end = ImGui::GetItemRectMax();
    const float y = end.y - (ListButtonHeight + size) / 2, arrow = end.x - Gap - size, text_right = has_arrow ? arrow - Gap / 2 : end.x - Gap;
    // letters are a bit below the middle of their line
    if (has_arrow)
        ImGui::RenderArrow(ImGui::GetWindowDrawList(), ImVec2(arrow, y + 2 * GetPixelSize()), DimColor, ImGuiDir_Right);
    // the title is more important
    const float text_start = start.x + ImGui::GetStyle().FramePadding.x + ImGui::CalcTextSize(title).x + 2 * Gap;
    const ImVec2 pos(std::max(text_right - ImGui::CalcTextSize(text).x, text_start), y), text_end(text_right, end.y);
    if (pos.x >= text_end.x)
        return chosen;
    ImGui::PushStyleColor(ImGuiCol_Text, text_color);
    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, text_end, text_end.x, text, text + strlen(text), nullptr);
    ImGui::PopStyleColor();
    return chosen;
}

struct ListItem
{
    const LinkConnect* Info;
    Plugin*            Connected; // or null
    const char*        Text;

    bool IsRefused() const { return Connected == nullptr; }
};

static Plugin* DrawPlugins(const Updater& u)
{
    std::vector<ListItem> items;
    for (Plugin& plugin : g_Plugins)
        if (plugin.HasMenu())
            items.push_back({ &plugin.Info, &plugin, plugin.Summary });
    for (const RefusedPlugin& plugin : g_RefusedPlugins)
        if (plugin.IsRunning())
            items.push_back({ &plugin.Info, nullptr, "Update needed" });
    if (items.empty())
    {
        AlignFirstText();
        ImGui::Text("No plugin with a menu is running");
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);
        return nullptr;
    }
    // the order that they connect in changes when one is restarted. the refused ones are below the others
    std::sort(items.begin(), items.end(), [](const ListItem& a, const ListItem& b)
    {
        if (a.IsRefused() != b.IsRefused())
            return b.IsRefused();
        return strcasecmp(a.Info->GetTitle(), b.Info->GetTitle()) < 0;
    });

    const ListItem* chosen = nullptr;
    const float count = items.size(), spacing = ImGui::GetStyle().ItemSpacing.y;
    ImGui::BeginChild("list", ImVec2(Width, std::min(count, ShownButtons) * (ListButtonHeight + spacing) - spacing), ImGuiChildFlags_NavFlattened);
    for (const ListItem& item : items)
    {
        const bool is_refused = item.IsRefused();
        ImGui::PushID(item.Info);
        if (is_refused)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, RefusedColor);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, RefusedHoveredColor);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, RefusedActiveColor);
        }
        if (DrawListButton(item.Info->GetTitle(), item.Text, is_refused ? BusyColor : DimColor, Width - GetScrollbarSpace(count, ShownButtons), !is_refused))
            chosen = &item;
        if (is_refused)
            ImGui::PopStyleColor(3);
        if (g_WasOpened && g_LastPlugin == item.Info->Name)
            ImGui::FocusItem();
        ImGui::PopID();
    }
    ImGui::EndChild();
    g_WasOpened = false;
    if (chosen == nullptr)
        return nullptr;
    g_LastPlugin = chosen->Info->Name;
    if (chosen->Connected != nullptr)
        return chosen->Connected;
    g_Refused = *chosen->Info;
    g_IsNewPage = true;
    if (u.State == UpdateState_Unknown)
        Updater_Check();
    return nullptr;
}

static std::string GetUpdateText(const Updater& u)
{
    switch (u.State)
    {
    case UpdateState_Checking:    return "Checking...";
    case UpdateState_Newest:      return "Up to date";
    case UpdateState_Available:   return u.Version + " is available";
    case UpdateState_Downloading: return "Downloading " + GetPercent(u);
    case UpdateState_Installing:  return "Installing...";
    case UpdateState_Installed:   return u.Version + " is installed";
    case UpdateState_Restarting:  return "Restarting...";
    default:                      return "Check for updates";
    }
}

static void OpenUpdates(const Updater& u)
{
    g_ShowsUpdates = g_IsNewPage = true;
    // that's what the button says
    if (u.State == UpdateState_Unknown)
        Updater_Check();
}

// looks like the end of the window and not like another plugin, until there's something new
static void DrawVersion(const Updater& u)
{
    const bool is_new = u.State == UpdateState_Available || u.State == UpdateState_Installed;
    DrawLineAbove();
    ImGui::PushStyleColor(ImGuiCol_Button, 0);
    ImGui::PushStyleColor(ImGuiCol_Text, DimColor);
    if (DrawListButton("Version " APP_VERSION, GetUpdateText(u).c_str(), is_new ? GoodColor : DimColor, Width))
        OpenUpdates(u);
    ImGui::PopStyleColor(2);
    if (std::exchange(g_WasUpdates, false))
        ImGui::FocusItem();
}

// ---- updates

// version is the new one, with or without a name
static std::string GetPageText(const Updater& u, const std::string& version, ImU32* color)
{
    *color = GoodColor;
    switch (u.State)
    {
    case UpdateState_Newest:      return "Up to date";
    case UpdateState_Available:   return version + " is available";
    case UpdateState_Installed:   return version + " is installed";
    default: break;
    }
    *color = BusyColor;
    switch (u.State)
    {
    case UpdateState_Checking:    return "Checking for updates...";
    case UpdateState_Downloading: return "Downloading " + version + " (" + GetPercent(u) + ")";
    case UpdateState_Installing:  return "Installing " + version + "...";
    case UpdateState_Restarting:  return "Restarting the plugins...";
    default:                      return "";
    }
}

static void DrawText(const std::string& text, ImU32 color)
{
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 6);
}

// the button is always the same one, so that it keeps the highlight
static bool DrawButton(const std::string& label, bool is_main, bool can_press = true)
{
    static constexpr ImVec2 size(Width, ControlHeight);
    // it isn't disabled, or the highlight would go to the next one
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, can_press ? 1 : ImGui::GetStyle().DisabledAlpha);
    const bool pressed = is_main ? MainButton((label + "###step").c_str(), size) : ImGui::Button((label + "###step").c_str(), size);
    ImGui::PopStyleVar();
    return pressed && can_press;
}

static void DrawStep(const Updater& u)
{
    const bool is_busy = u.State == UpdateState_Checking || u.State == UpdateState_Restarting;
    switch (u.State)
    {
    case UpdateState_Available:
        if (!u.Summary.empty())
            DrawText(u.Summary, IM_COL32_WHITE);
        if (DrawButton("Download and install (" + GetSizeText(u.Size) + ")", true))
            Updater_Install();
        SmallHint("Updates your plugins and keeps your settings.");
        break;
    case UpdateState_Downloading:
    case UpdateState_Installing:
        ImGui::ProgressBar(u.State == UpdateState_Downloading ? (float)u.Received / u.Size : 1, ImVec2(Width, ControlHeight), "");
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);
        if (DrawButton("Cancel", false, u.State == UpdateState_Downloading))
            Updater_Cancel();
        break;
    case UpdateState_Installed:
    case UpdateState_Restarting:
        DrawText("Restart the plugins to use the new version", IM_COL32_WHITE);
        if (DrawButton("Restart now", true, !is_busy))
            Updater_Restart();
        SmallHint("This closes the menu and stops the FTP server.");
        break;
    default:
        if (DrawButton(!u.Error.empty() ? "Try again" : u.State == UpdateState_Newest ? "Check again" : "Check for updates", false, !is_busy))
            Updater_Check();
        break;
    }
}

static void DrawDailySwitch(const Updater& u)
{
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);
    const ImVec2 start = ImGui::GetCursorPos();
    static constexpr float text_width = Width - ControlHeight, space = (RowHeight - ControlHeight) / 2;
    DrawRowText(ImGui::GetCursorScreenPos(), Width, 0, text_width - Gap, DimColor, "Check automatically", "When you open this menu, at most once a day");
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    const bool tapped = ImGui::InvisibleButton("text", ImVec2(text_width, RowHeight - space)); // the window has space below it
    ImGui::PopItemFlag();
    ImGui::SetCursorPos(ImVec2(start.x + text_width, start.y + space));
    bool checks = u.ChecksDaily;
    if (ThemeCheckbox("##daily", &checks) || tapped)
        Updater_SetChecksDaily(!u.ChecksDaily);
    if (u.CantSave)
        ImGui::TextColored(ImColor(ErrorColor), "Can't save that, see /logs/nx2-imgui.log");
}

static void DrawUpdates(const Updater& u)
{
    ImU32 color;
    const std::string text = GetPageText(u, u.Version, &color);
    const bool goes_back = DrawPage(Width, ButtonWidth, color, "Version " APP_VERSION, text.c_str(), "Back", [&]
    {
        DrawLineAbove();
        if (!u.Error.empty())
            DrawText(u.Error, ErrorColor);
        DrawStep(u);
        // later there is something else to do
        if (u.State <= UpdateState_Available)
            DrawDailySwitch(u);
    });
    if (goes_back)
    {
        g_ShowsUpdates = false;
        g_IsNewPage = true;
        g_WasUpdates = true;
    }
}

// ---- a plugin that needs a newer version

static void DrawRefused(const Updater& u)
{
    ImU32 color = DimColor;
    const std::string text = u.State == UpdateState_Newest ? "No newer nx2-imgui is available" : GetPageText(u, "nx2-imgui " + u.Version, &color);
    const bool goes_back = DrawPage(Width, ButtonWidth, BusyColor, g_Refused.GetTitle(), "Needs a newer nx2-imgui", "Back", [&]
    {
        DrawLineAbove();
        if (!text.empty())
            DrawText(text, color);
        if (!u.Error.empty())
            DrawText(u.Error, ErrorColor);
        DrawStep(u);
    });
    if (goes_back)
    {
        g_Refused = {};
        g_IsNewPage = g_WasOpened = true;
    }
}

// ----

void Menu_Open()
{
    g_IsNewPage = g_WasOpened = true;
    g_ShowsUpdates = false;
    g_Refused = {};
    Updater_Open();
}

static void DrawWaiting(const Plugin& plugin)
{
    AlignFirstText();
    if (plugin.Problem == LinkProblem_NoMemory)
        ImGui::TextWrapped("There isn't enough memory to open %s. Stop another plugin first.", plugin.GetTitle());
    else if (plugin.Problem == LinkProblem_TooLarge)
        ImGui::TextWrapped("%s can't be shown, there is too much in its menu.", plugin.GetTitle());
    else
        ImGui::TextWrapped("Waiting for %s", plugin.GetTitle());
}

Plugin* Menu_Draw(Plugin* open)
{
    const Updater& u = Updater_Update();
    PushTheme();
    const bool shows_updates = open == nullptr && g_ShowsUpdates, shows_refused = open == nullptr && g_Refused.Version != 0, is_page = shows_updates || shows_refused;
    ImGui::SetNextWindowPos(ImVec2(640, is_page ? UpdatesTop : 360), ImGuiCond_Always, ImVec2(0.5f, is_page ? 0 : 0.5f));
    ImGui::SetNextWindowContentSize(ImVec2(Width, 0));
    BeginWindow("nx2-imgui", ImGuiWindowFlags_NoMove);
    if (std::exchange(g_IsNewPage, false))
    {
        ImGui::FocusWindow(ImGui::GetCurrentWindow());
        ImGui::NavInitWindow(ImGui::GetCurrentWindow(), true);
    }
    if (open != nullptr)
        DrawWaiting(*open);
    else if (shows_updates)
        DrawUpdates(u);
    else if (shows_refused)
        DrawRefused(u);
    else
    {
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0, 0.5f));
        open = DrawPlugins(u);
        DrawVersion(u);
        ImGui::PopStyleVar();
    }
    ImGui::End();
    PopTheme();
    return open;
}
