#include "menu.h"
#include "nx2-imgui/theme.h"
#include "updater.h"
#include <algorithm>
#include <strings.h>
#include <utility>
#include <vector>

static constexpr float Width = 480, ButtonWidth = 104, ShownButtons = 9.5f; // half of one shows that there are more
// in the middle, its buttons would move with each step. a list of 5 starts here too
static constexpr float UpdatesTop = 166;
static constexpr float DetailsWidth = 760, DetailsListWidth = 264, ShownDetails = 8.5f;

// the button of a plugin that needs a newer version
static constexpr ImU32 RefusedColor = IM_COL32(74, 60, 36, 255), RefusedHoveredColor = IM_COL32(94, 76, 46, 255), RefusedActiveColor = IM_COL32(60, 48, 29, 255);

enum Page
{
    Page_List,
    Page_Refused, // a plugin that needs a newer version
    Page_Details, // of all plugins
    Page_Updates,
};

static Page g_Page;
static bool g_IsNewPage; // the highlight is still where it was on the other one
static Page g_LastPage; // what opened it gets the highlight back
static bool g_WasOpened; // or the page of a refused plugin was closed
static LinkConnect g_Refused; // the plugin of Page_Refused
static std::string g_DetailsOf; // the plugin that is chosen on Page_Details
static std::string g_LastPlugin; // that was chosen. it gets the highlight back the next time

static void OpenPage(Page page)
{
    g_LastPage = std::exchange(g_Page, page);
    g_IsNewPage = true;
}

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
    ImGui::PushID(title);
    const bool chosen = ImGui::Button("##item", ImVec2(width, ListButtonHeight)) && !WasDragged();
    ImGui::PopID();
    DragList();
    const float size = ImGui::GetFontSize();
    const ImVec2 start = ImGui::GetItemRectMin(), end = ImGui::GetItemRectMax();
    const float y = end.y - (ListButtonHeight + size) / 2, arrow = end.x - Gap - size, text_right = has_arrow ? arrow - Gap / 2 : end.x - Gap;
    ImDrawList* list = ImGui::GetWindowDrawList();
    // letters are a bit below the middle of their line
    if (has_arrow)
        ImGui::RenderArrow(list, ImVec2(arrow, y + 2 * GetPixelSize()), DimColor, ImGuiDir_Right);
    // even the longest title leaves room for "Update needed"
    const float left = start.x + Gap, text_width = ImGui::CalcTextSize(text).x;
    const float text_start = std::max(text_right - text_width, left + std::min(ImGui::CalcTextSize(title).x, width / 2) + 2 * Gap);
    const float title_end = *text ? text_start - 2 * Gap : text_right;
    const bool highlighted = ImGui::IsItemHovered();
    if (highlighted)
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_WHITE);
    ImGui::RenderTextEllipsis(list, ImVec2(left, y), ImVec2(title_end, end.y), title_end, title, title + strlen(title), nullptr);
    if (highlighted)
        ImGui::PopStyleColor();
    if (!*text)
        return chosen;
    ImGui::PushStyleColor(ImGuiCol_Text, text_color);
    ImGui::RenderTextEllipsis(list, ImVec2(text_start, y), ImVec2(text_right, end.y), text_right, text, text + strlen(text), nullptr);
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

static std::vector<ListItem> GetItems(bool only_menus)
{
    std::vector<ListItem> items;
    for (Plugin& plugin : g_Plugins)
        if (only_menus ? plugin.HasMenu() : plugin.IsConnected())
            items.push_back({ &plugin.Info, &plugin, plugin.Summary });
    for (const RefusedPlugin& plugin : g_RefusedPlugins)
        if (plugin.IsRunning())
            items.push_back({ &plugin.Info, nullptr, "Update needed" });
    // the order that they connect in changes when one is restarted. the refused ones are below the others
    std::sort(items.begin(), items.end(), [](const ListItem& a, const ListItem& b)
    {
        if (a.IsRefused() != b.IsRefused())
            return b.IsRefused();
        return strcasecmp(a.Info->GetTitle(), b.Info->GetTitle()) < 0;
    });
    return items;
}

static Plugin* DrawPlugins(const Updater& u)
{
    const std::vector<ListItem> items = GetItems(true);
    if (items.empty())
    {
        AlignFirstText();
        ImGui::Text("No plugin with a menu is running");
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);
        return nullptr;
    }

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
    OpenPage(Page_Refused);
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
    OpenPage(Page_Updates);
    // that's what the button says
    if (u.State == UpdateState_Unknown)
        Updater_Check();
}

// looks like the end of the window and not like more plugins, until there's something new
static void DrawListEnd(const Updater& u)
{
    const bool is_new = u.State == UpdateState_Available || u.State == UpdateState_Installed;
    const Page last = std::exchange(g_LastPage, Page_List);
    DrawLineAbove();
    ImGui::PushStyleColor(ImGuiCol_Button, 0);
    ImGui::PushStyleColor(ImGuiCol_Text, DimColor);
    if (DrawListButton("Plugin details", "Versions and authors", DimColor, Width))
    {
        g_DetailsOf.clear();
        OpenPage(Page_Details);
    }
    if (last == Page_Details)
        ImGui::FocusItem();
    if (DrawListButton("Version " APP_VERSION, GetUpdateText(u).c_str(), is_new ? GoodColor : DimColor, Width))
        OpenUpdates(u);
    if (last == Page_Updates)
        ImGui::FocusItem();
    ImGui::PopStyleColor(2);
}

// ---- what plugins say about themselves

static void DrawDetail(const char* label, const char* value)
{
    if (!*value)
        return;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Gap);
    SmallHint(label);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - ImGui::GetStyle().ItemInnerSpacing.y);
    ImGui::TextWrapped("%s", value);
}

static void DrawDetailsOf(const ListItem& item, float height)
{
    const LinkConnect& info = *item.Info;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImGui::GetStyle().WindowPadding);
    ImGui::BeginChild("details", ImVec2(0, height), ImGuiChildFlags_FrameStyle, ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar();
    AlignFirstText();
    ImGui::PushFont(nullptr, 24);
    ImGui::TextWrapped("%s", info.GetTitle());
    ImGui::PopFont();
    if (strcmp(info.GetTitle(), info.Name) != 0)
        SmallHint(info.Name);
    if (item.IsRefused())
        ImGui::TextColored(ImColor(BusyColor), "Needs a newer nx2-imgui");
    else if (!info.HasMenu && info.HasHud)
        ImGui::TextDisabled("HUD only");
    Separator();
    if (!*info.PluginVersion && !*info.Author && !*info.Repository)
        ImGui::TextDisabled("This plugin provided no details.");
    else
    {
        DrawDetail("Version", info.PluginVersion);
        DrawDetail("Author", info.Author);
        DrawDetail("Repository", info.Repository);
    }
    ImGui::EndChild();
}

static void DrawDetails()
{
    const std::vector<ListItem> items = GetItems(false);
    const bool goes_back = DrawPage(DetailsWidth, ButtonWidth, DimColor, "Plugin details", "", "Back", [&]
    {
        DrawLineAbove();
        if (items.empty())
            return ImGui::TextDisabled("No plugins are running");
        const float count = items.size(), width = DetailsListWidth - GetScrollbarSpace(count, ShownDetails);
        // leave room for a wrapped title and repository even with just a few plugins
        const float height = std::clamp(count, 6.0f, ShownDetails) * RowHeight;
        auto chosen = std::find_if(items.begin(), items.end(), [](const ListItem& item) { return g_DetailsOf == item.Info->Name; });
        if (chosen == items.end())
        {
            chosen = items.begin();
            ImGui::SetNextWindowScroll(ImVec2(0, 0));
        }
        ImGui::BeginChild("plugins", ImVec2(DetailsListWidth, height), ImGuiChildFlags_NavFlattened);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        for (auto it = items.begin(); it != items.end(); ++it)
        {
            ImGui::PushID(it->Info);
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            if (ThemeListItem("##plugin", ImVec2(width, RowHeight), it == chosen, true))
                chosen = it;
            const char* text = it->IsRefused() ? it->Text : it->Info->PluginVersion;
            const ImU32 color = it == chosen ? IM_COL32_WHITE : it->IsRefused() ? BusyColor : DimColor;
            DrawRowText(pos, 0, Gap, width - Gap, color, it->Info->GetTitle(), text);
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
        ImGui::EndChild();
        g_DetailsOf = chosen->Info->Name;
        ImGui::SameLine();
        DrawDetailsOf(*chosen, height);
    });
    if (goes_back)
        OpenPage(Page_List);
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
        OpenPage(Page_List);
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
        OpenPage(Page_List);
        g_WasOpened = true;
    }
}

// ----

void Menu_Open()
{
    g_IsNewPage = g_WasOpened = true;
    g_Page = g_LastPage = Page_List;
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
    const Page page = open == nullptr ? g_Page : Page_List;
    const bool has_steps = page == Page_Updates || page == Page_Refused;
    ImGui::SetNextWindowPos(ImVec2(640, has_steps ? UpdatesTop : 360), ImGuiCond_Always, ImVec2(0.5f, has_steps ? 0 : 0.5f));
    ImGui::SetNextWindowContentSize(ImVec2(page == Page_Details ? DetailsWidth : Width, 0));
    BeginWindow("nx2-imgui", ImGuiWindowFlags_NoMove);
    if (std::exchange(g_IsNewPage, false))
    {
        ImGui::FocusWindow(ImGui::GetCurrentWindow());
        ImGui::NavInitWindow(ImGui::GetCurrentWindow(), true);
    }
    if (open != nullptr)
        DrawWaiting(*open);
    else if (page == Page_Updates)
        DrawUpdates(u);
    else if (page == Page_Refused)
        DrawRefused(u);
    else if (page == Page_Details)
        DrawDetails();
    else
    {
        open = DrawPlugins(u);
        DrawListEnd(u);
    }
    ImGui::End();
    PopTheme();
    return open;
}
