#define IMGUI_DEFINE_MATH_OPERATORS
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

// the main menu has its own header and a fixed bar below the scrolling list
static constexpr float MenuWidth = 512, PluginHeight = 56, FooterHeight = 68, MenuText = 18;
static constexpr ImU32 MenuColor = IM_COL32(32, 35, 41, 255), FooterColor = IM_COL32(43, 47, 54, 255);
static constexpr ImU32 AccentColor = IM_COL32(103, 186, 255, 255), HighlightColor = IM_COL32(32, 59, 86, 255);
static constexpr ImU32 SecondaryColor = IM_COL32(174, 183, 198, 255);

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

static void DrawMenuHeader()
{
    static constexpr float height = 64;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRect(pos + ImVec2(24, 20), pos + ImVec2(37, 38), AccentColor, 3, 2.3f);
    list->AddRect(pos + ImVec2(32, 27), pos + ImVec2(45, 45), AccentColor, 3, 2.3f);
    ImGui::PushFont(nullptr, 26);
    list->AddText(pos + ImVec2(60, 18), IM_COL32_WHITE, "nx2-imgui");
    ImGui::PopFont();
    ImGui::PushFont(nullptr, MenuText);
    const char* version = "v" APP_VERSION;
    list->AddText(pos + ImVec2(MenuWidth - 24 - ImGui::CalcTextSize(version).x, 22), SecondaryColor, version);
    ImGui::PopFont();
    DrawLine(pos + ImVec2(0, height - 2 * GetPixelSize()), MenuWidth);
    ImGui::Dummy(ImVec2(MenuWidth, height));
}

// the whole row can be tapped. the highlight stays inside the list when it scrolls
static bool MenuButton(const char* label, ImVec2 size, ImVec2 inset, bool* highlighted)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImRect box(pos, pos + size);
    const ImGuiID id = ImGui::GetID(label);
    ImGui::ItemSize(size);
    *highlighted = false;
    if (!ImGui::ItemAdd(box, id))
        return false;
    bool hovered, held;
    const bool pressed = ImGui::ButtonBehavior(box, id, &hovered, &held);
    *highlighted = hovered || held;
    if (*highlighted)
    {
        ImDrawList* list = ImGui::GetWindowDrawList();
        const float rounding = ImGui::GetStyle().FrameRounding;
        list->AddRectFilled(box.Min + inset, box.Max - inset, held ? MainActiveColor : HighlightColor, rounding);
        list->AddRect(box.Min + inset, box.Max - inset, AccentColor, rounding, 2.6f);
    }
    return pressed && !WasDragged();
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

static void DrawPluginText(const ListItem& item, ImVec2 pos, float width, bool highlighted)
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 arrow = pos + ImVec2(width - 34, PluginHeight / 2);
    const ImU32 color = highlighted ? AccentColor : SecondaryColor;
    list->AddLine(arrow + ImVec2(-3, -5), arrow + ImVec2(2, 0), color, 2);
    list->AddLine(arrow + ImVec2(2, 0), arrow + ImVec2(-3, 5), color, 2);

    const char* title = item.Info->GetTitle();
    const float left = pos.x + 30, right = arrow.x - 28;
    float end = right;
    if (*item.Text)
    {
        // even the longest title leaves room for "Update needed"
        const float min_x = left + std::min(ImGui::CalcTextSize(title).x, width / 2) + 2 * Gap;
        const bool on = strcmp(item.Text, "On") == 0;
        ImGui::PushFont(nullptr, MenuText);
        const float start = right - ImGui::CalcTextSize(item.Text).x;
        const float x = item.IsRefused() ? start : std::max(min_x, start);
        if (on)
            list->AddCircleFilled(ImVec2(x - 16, arrow.y), 4, GoodColor);
        ImGui::PushStyleColor(ImGuiCol_Text, item.IsRefused() ? BusyColor : on ? GoodColor : SecondaryColor);
        ImGui::RenderTextEllipsis(list, ImVec2(x, arrow.y - 10), ImVec2(right, arrow.y + 12), right, item.Text, item.Text + strlen(item.Text), nullptr);
        ImGui::PopStyleColor();
        ImGui::PopFont();
        end = x - 2 * Gap - (on ? 20 : 0);
    }
    ImGui::RenderTextEllipsis(list, ImVec2(left, arrow.y - 11), ImVec2(end, arrow.y + 12), end, title, title + strlen(title), nullptr);
}

static Plugin* DrawPlugins(const Updater& u)
{
    const std::vector<ListItem> items = GetItems(true);
    if (items.empty())
    {
        ImGui::GetWindowDrawList()->AddText(ImGui::GetCursorScreenPos() + ImVec2(30, 18), SecondaryColor, "No plugin with a menu is running");
        ImGui::Dummy(ImVec2(MenuWidth, PluginHeight));
        return nullptr;
    }

    const ListItem* chosen = nullptr;
    const float count = items.size(), width = MenuWidth - GetScrollbarSpace(count, ShownButtons);
    ImGui::BeginChild("list", ImVec2(MenuWidth, std::min(count, ShownButtons) * PluginHeight), ImGuiChildFlags_NavFlattened);
    bool was_highlighted = false;
    for (const ListItem& item : items)
    {
        ImGui::PushID(item.Info);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        bool highlighted;
        if (MenuButton("plugin", ImVec2(width, PluginHeight), ImVec2(Gap, 2), &highlighted))
            chosen = &item;
        DragList();
        if (g_WasOpened && g_LastPlugin == item.Info->Name)
            ImGui::FocusItem();
        if (!highlighted && !was_highlighted && &item != &items.front())
            DrawLine(pos + ImVec2(26, 0), width - 52);
        if (ImGui::IsItemVisible())
            DrawPluginText(item, pos, width, highlighted);
        was_highlighted = highlighted;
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
    default:                      return "";
    }
}

static bool DrawFooterButton(Page page, const std::string& status = {}, ImU32 color = SecondaryColor)
{
    const char* label = page == Page_Details ? "Plugin details" : "Updates";
    bool highlighted;
    const bool pressed = MenuButton(label, ImVec2(MenuWidth / 2, FooterHeight), ImVec2(8, 8), &highlighted);
    const ImVec2 center = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter();
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImGui::PushFont(nullptr, MenuText);
    const ImVec2 icon = center - ImVec2(ImGui::CalcTextSize(label).x / 2 + 6, status.empty() ? 0 : 10);
    const ImU32 icon_color = highlighted ? IM_COL32_WHITE : AccentColor;
    if (page == Page_Details)
    {
        list->AddCircle(icon, 9, icon_color, 0, 2);
        list->AddCircleFilled(icon - ImVec2(0, 4), 1.3f, icon_color);
        list->AddLine(icon - ImVec2(0, 1), icon + ImVec2(0, 5), icon_color, 2);
    }
    else
    {
        list->PathArcTo(icon, 8, -0.33f, 5.48f);
        list->PathStroke(icon_color, 2);
        list->AddLine(icon + ImVec2(6, -11), icon + ImVec2(6, -5), icon_color, 2);
        list->AddLine(icon + ImVec2(6, -5), icon + ImVec2(0, -5), icon_color, 2);
    }
    list->AddText(icon + ImVec2(21, -10), IM_COL32_WHITE, label);
    ImGui::PopFont();
    if (!status.empty())
    {
        ImGui::PushFont(nullptr, SmallText);
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        const float space = MenuWidth / 4 - 16;
        const ImVec2 start = center + ImVec2(-std::min(space, ImGui::CalcTextSize(status.c_str()).x / 2), 2), end = center + ImVec2(space, 22);
        ImGui::RenderTextEllipsis(list, start, end, end.x, status.c_str(), status.c_str() + status.size(), nullptr);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
    return pressed;
}

static void DrawFooter(const Updater& u)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(pos, pos + ImVec2(MenuWidth, FooterHeight), FooterColor, ImGui::GetStyle().WindowRounding, ImDrawFlags_RoundCornersBottom);
    DrawLine(pos, MenuWidth);
    list->AddLine(pos + ImVec2(MenuWidth / 2, 20), pos + ImVec2(MenuWidth / 2, FooterHeight - 20), LineColor, 2 * GetPixelSize());

    const Page last = std::exchange(g_LastPage, Page_List);
    if (DrawFooterButton(Page_Details))
    {
        g_DetailsOf.clear();
        OpenPage(Page_Details);
    }
    if (last == Page_Details)
        ImGui::FocusItem();
    ImGui::SameLine();
    const bool is_new = u.State == UpdateState_Available || u.State == UpdateState_Installed;
    if (DrawFooterButton(Page_Updates, GetUpdateText(u), is_new ? GoodColor : SecondaryColor))
    {
        OpenPage(Page_Updates);
        if (u.State == UpdateState_Unknown)
            Updater_Check();
    }
    if (last == Page_Updates)
        ImGui::FocusItem();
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
    const bool is_list = open == nullptr && page == Page_List;
    if (is_list)
    {
        ImGui::PushStyleColor(ImGuiCol_WindowBg, MenuColor);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    }
    ImGui::SetNextWindowContentSize(ImVec2(is_list ? MenuWidth : page == Page_Details ? DetailsWidth : Width, 0));
    BeginWindow("nx2-imgui", ImGuiWindowFlags_NoMove | (is_list ? ImGuiWindowFlags_NoTitleBar : 0));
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
        DrawMenuHeader();
        open = DrawPlugins(u);
        DrawFooter(u);
    }
    ImGui::End();
    if (is_list)
    {
        ImGui::PopStyleVar(4);
        ImGui::PopStyleColor();
    }
    PopTheme();
    return open;
}
