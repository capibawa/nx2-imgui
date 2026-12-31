#define IMGUI_DEFINE_MATH_OPERATORS
#include "menu.h"
#include "nx2-imgui/theme/lists.h"
#include "nx2-imgui/theme/settings.h"
#include "text_view.h"
#include "updater.h"
#include <algorithm>
#include <errno.h>
#include <stdio.h>
#include <strings.h>
#include <utility>
#include <vector>

static constexpr float Width = 480, ShownButtons = 9.5f; // half of one shows that there are more
static constexpr float DetailsWidth = 760, DetailsListWidth = 260, ShownDetails = 8.5f;

static constexpr float MenuWidth = Width + 2 * Theme::WindowPadding, HeaderHeight = 64, PluginHeight = 56, FooterHeight = 68;
// where a list of 5 starts. in the middle, the buttons would move from page to page, and with each step of an update
static constexpr float PageTop = (720 - HeaderHeight - 5 * PluginHeight - FooterHeight) / 2;
// of the details and the logs, which are higher
static constexpr float DetailsTop = 44;

enum Page
{
    Page_List,
    Page_Refused, // a plugin that needs a newer version
    Page_Settings,
    Page_Details, // of all plugins
    Page_Log,     // of the plugin that is chosen there
    Page_Updates,
};

static Page        g_Page;
static bool        g_IsNewPage;  // the highlight is still where it was on the other one
static Page        g_LastPage;   // what opened it gets the highlight back
static bool        g_WasOpened;  // or the page of a refused plugin was closed
static LinkConnect g_Refused;    // the plugin of Page_Refused
static std::string g_DetailsOf;  // the plugin that is chosen on Page_Details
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
    Theme::Separator();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);
}

static void DrawText(const std::string& text, ImU32 color)
{
    Theme::TextWrapped(color, 0, "%s", text.c_str());
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 6);
}

static void DrawMenuHeader()
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRect(pos + ImVec2(24, 20), pos + ImVec2(37, 38), Theme::AccentColor, 3, 2.3f);
    list->AddRect(pos + ImVec2(32, 27), pos + ImVec2(45, 45), Theme::AccentColor, 3, 2.3f);
    ImGui::PushFont(nullptr, 26);
    list->AddText(pos + ImVec2(60, 18), Theme::TextColor, "nx2-imgui");
    ImGui::PopFont();
    ImGui::PushFont(nullptr, Theme::Detail::MenuTextSize);
    const char* version = "v" APP_VERSION;
    list->AddText(pos + ImVec2(MenuWidth - 24 - ImGui::CalcTextSize(version).x, 22), Theme::DimColor, version);
    ImGui::PopFont();
    Theme::DrawLine(pos + ImVec2(0, HeaderHeight - 2 * Theme::GetPixelSize()), MenuWidth);
    ImGui::Dummy(ImVec2(MenuWidth, HeaderHeight));
}

struct ListItem
{
    const LinkConnect* Info;
    Plugin*            Connected; // or null
    const char*        Text;
    OverlayDot         Dot;

    bool IsRefused() const { return Connected == nullptr; }
};

static const std::vector<ListItem>& GetItems(bool only_menus)
{
    static std::vector<ListItem> items;
    items.clear();
    items.reserve(MaxPlugins);
    for (Plugin& plugin : g_Plugins)
        if (only_menus ? plugin.HasMenu() : plugin.IsConnected())
            items.push_back({ &plugin.Info, &plugin, plugin.Summary, plugin.Dot });
    for (const RefusedPlugin& plugin : g_RefusedPlugins)
        if (plugin.IsRunning())
            items.push_back({ &plugin.Info, nullptr, "Update needed", OverlayDot_Busy });
    // the order that they connect in changes when one is restarted. the refused ones are below the others
    std::sort(items.begin(), items.end(), [](const ListItem& a, const ListItem& b)
    {
        if (a.IsRefused() != b.IsRefused())
            return b.IsRefused();
        return strcasecmp(a.Info->GetTitle(), b.Info->GetTitle()) < 0;
    });
    return items;
}

static ImU32 GetDotColor(OverlayDot dot)
{
    switch (dot)
    {
    case OverlayDot_Good:  return Theme::GoodColor;
    case OverlayDot_Busy:  return Theme::BusyColor;
    case OverlayDot_Error: return Theme::ErrorColor;
    default:               return Theme::DimColor;
    }
}

static void DrawPluginText(const ListItem& item, ImVec2 pos, float width, bool highlighted)
{
    const ImVec2 arrow = pos + ImVec2(width - 22, PluginHeight / 2);
    Theme::DrawChevron(arrow, highlighted);

    const char* title = item.Info->GetTitle();
    const float left = pos.x + 18, right = arrow.x - 28;
    float end = right;
    if (*item.Text)
    {
        // a long title gets at most half, so that "Update needed" still fits
        const float min_x = left + std::min(ImGui::CalcTextSize(title).x, width / 2) + 2 * Theme::Gap;
        const bool has_dot = item.Dot != OverlayDot_None;
        const ImU32 color = GetDotColor(item.Dot);
        ImGui::PushFont(nullptr, Theme::Detail::MenuTextSize);
        const float start = right - ImGui::CalcTextSize(item.Text).x;
        const float x = item.IsRefused() ? start : std::max(min_x, start);
        if (has_dot)
            Theme::DrawStatusDot(ImVec2(x - 16, arrow.y), color);
        Theme::DrawText(ImVec2(x, arrow.y - 10), right - x, item.Text, color);
        ImGui::PopFont();
        end = x - 2 * Theme::Gap - (has_dot ? 20 : 0);
    }
    Theme::DrawText(ImVec2(left, arrow.y - 11), end - left, title);
}

static Plugin* DrawPlugins(const Updater& u)
{
    const auto& items = GetItems(true);
    if (items.empty())
    {
        ImGui::SetCursorPosX(30);
        const float width = MenuWidth - 60;
        Theme::Detail::DrawRowText(ImGui::GetCursorScreenPos(), 0, 0, width, Theme::DimColor,
                                   "No plugin menus", "Add plugins to /kaihen/plugins and restart kaiHEN.");
        ImGui::Dummy(ImVec2(width, Theme::RowHeight));
        return nullptr;
    }

    const ListItem* chosen = nullptr;
    // this window has no padding, so the space at both sides is up to the list
    const float count = items.size(), width = MenuWidth - Theme::Gap - (count > ShownButtons ? ImGui::GetStyle().ScrollbarSize : Theme::Gap);
    ImGui::SetCursorPosX(Theme::Gap);
    Theme::BeginScrollArea("list", ImVec2(width, std::min(count, ShownButtons) * PluginHeight));
    bool was_highlighted = false;
    for (const ListItem& item : items)
    {
        ImGui::PushID(item.Info);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        bool highlighted;
        if (Theme::FlatButton("plugin", ImVec2(width, PluginHeight), ImVec2(0, 2), &highlighted))
            chosen = &item;
        if (g_WasOpened && g_LastPlugin == item.Info->Name)
            ImGui::FocusItem();
        if (!highlighted && !was_highlighted && &item != &items.front())
            Theme::DrawLine(pos + ImVec2(14, 0), width - 28);
        if (ImGui::IsItemVisible())
            DrawPluginText(item, pos, width, highlighted);
        was_highlighted = highlighted;
        ImGui::PopID();
    }
    Theme::EndScrollArea();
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

// the dot on Settings leads to the one on Updates
static ImU32 GetUpdateMark(const Updater& u)
{
    if (!u.Error.empty())
        return Theme::ErrorColor;
    return u.State == UpdateState_Available || u.State == UpdateState_Installed ? Theme::GoodColor : 0;
}

struct UpdateStatus
{
    std::string Text;
    ImU32       Color;
};

static UpdateStatus GetUpdateStatus(const Updater& u)
{
    // after a failure, State is the step before it, so that the same button tries again
    if (!u.Error.empty())
    {
        if (u.State == UpdateState_Installed)
            return { "Restart failed", Theme::ErrorColor };
        return { u.State == UpdateState_Available ? "Update failed" : "Check failed", Theme::ErrorColor };
    }
    switch (u.State)
    {
    case UpdateState_Checking:    return { "Checking for updates...", Theme::BusyColor };
    case UpdateState_Newest:      return { "Up to date", Theme::GoodColor };
    case UpdateState_Available:   return { u.Version + " is available", Theme::GoodColor };
    case UpdateState_Downloading: return { "Downloading " + u.Version + " (" + GetPercent(u) + ")", Theme::BusyColor };
    case UpdateState_Installing:  return { "Installing " + u.Version + "...", Theme::BusyColor };
    case UpdateState_Installed:   return { "Restart to use " + u.Version, Theme::GoodColor };
    case UpdateState_Restarting:  return { "Restarting plugins...", Theme::BusyColor };
    default:                      return {};
    }
}

static bool DrawFooterButton(Page page, ImU32 dot_color = 0)
{
    const char* label = page == Page_Details ? "Plugin details" : "Settings";
    bool highlighted;
    const bool pressed = Theme::FlatButton(label, ImVec2(MenuWidth / 2, FooterHeight), ImVec2(8, 8), &highlighted);
    const ImVec2 center = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter();
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImGui::PushFont(nullptr, Theme::Detail::MenuTextSize);
    const ImVec2 icon = center - ImVec2(ImGui::CalcTextSize(label).x / 2 + 6, 0);
    const ImU32 icon_color = highlighted ? Theme::TextColor : Theme::AccentColor;
    if (page == Page_Details)
    {
        list->AddCircle(icon, 9, icon_color, 0, 2);
        list->AddCircleFilled(icon - ImVec2(0, 4), 1.3f, icon_color);
        list->AddLine(icon - ImVec2(0, 1), icon + ImVec2(0, 5), icon_color, 2);
    }
    else
    {
        for (int i = -1; i <= 1; i++)
        {
            const ImVec2 line = icon + ImVec2(0, i * 7);
            list->AddLine(line - ImVec2(9, 0), line + ImVec2(9, 0), icon_color, 2);
            list->AddCircleFilled(line + ImVec2(i == 0 ? 4 : -4, 0), 3, icon_color);
        }
    }
    list->AddText(icon + ImVec2(21, -10), Theme::TextColor, label);
    ImGui::PopFont();
    if (dot_color)
    {
        const ImVec2 dot = icon + ImVec2(10, -9);
        const ImU32 back = !highlighted ? Theme::Detail::PanelColor : ImGui::IsItemActive() ? Theme::Detail::HeldColor : Theme::HighlightColor;
        list->AddCircleFilled(dot, 6.5f, back); // or it would touch the icon
        Theme::DrawStatusDot(dot, dot_color);
    }
    return pressed;
}

static void DrawFooter(const Updater& u)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(pos, pos + ImVec2(MenuWidth, FooterHeight), Theme::Detail::PanelColor, ImGui::GetStyle().WindowRounding, ImDrawFlags_RoundCornersBottom);
    Theme::DrawLine(pos, MenuWidth);
    list->AddLine(pos + ImVec2(MenuWidth / 2, 20), pos + ImVec2(MenuWidth / 2, FooterHeight - 20), Theme::LineColor, 2 * Theme::GetPixelSize());

    const Page last = std::exchange(g_LastPage, Page_List);
    if (DrawFooterButton(Page_Details))
    {
        g_DetailsOf.clear();
        OpenPage(Page_Details);
    }
    if (last == Page_Details)
        ImGui::FocusItem();
    ImGui::SameLine();
    if (DrawFooterButton(Page_Settings, GetUpdateMark(u)))
        OpenPage(Page_Settings);
    if (last == Page_Settings)
        ImGui::FocusItem();
}

// ---- what plugins say about themselves, and their logs

static constexpr size_t MaxLogSize = 0x8000; // of the end that is shown

static struct
{
    std::string Title, Path, Text;
    const char* Problem; // or null
    TextView    View;
} g_Log;

// the times have spaces before them for longer ones. those that all lines have are only wasted space here
static void RemoveIndent(std::string& text)
{
    size_t indent = text.size();
    for (size_t start = 0; start < text.size();)
    {
        const size_t end = std::min(text.find_first_not_of(' ', start), text.size());
        indent = std::min(indent, end - start);
        start = std::min(text.find('\n', end), text.size() - 1) + 1;
    }
    text.erase(0, indent);
    for (size_t end = 0; (end = text.find('\n', end)) != std::string::npos;)
        text.erase(++end, indent);
}

static void ReadLog(const LinkConnect& info)
{
    g_Log = { info.GetTitle(), std::string("/logs/") + info.Name + ".log", "", "Can't read the log", {} };
    if (!Overlay_OpenSdCard())
        return;
    FILE* f = fopen(("sdmc:" + g_Log.Path).c_str(), "rb");
    if (!f)
    {
        if (errno == ENOENT)
            g_Log.Problem = "This plugin has no log";
        return;
    }
    // the plugin can't write to it until it's closed, so that is done right away
    std::string& text = g_Log.Text;
    long start = -1;
    if (fseek(f, 0, SEEK_END) == 0)
        start = std::max(ftell(f) - (long)MaxLogSize, 0L);
    bool ok = start >= 0 && fseek(f, start, SEEK_SET) == 0;
    if (ok)
    {
        text.resize(MaxLogSize);
        text.resize(fread(text.data(), 1, text.size(), f));
        ok = !ferror(f);
    }
    fclose(f);
    if (!ok)
        return;
    if (start > 0)
    {
        text.erase(0, text.find('\n') + 1); // the first line is cut off
        g_Log.Path.insert(0, "End of ");
    }
    while (!text.empty() && text.back() == '\n')
        text.pop_back();
    RemoveIndent(text);
    g_Log.Problem = text.empty() ? "The log is empty" : nullptr;
}

static void DrawDetail(const char* label, const char* value)
{
    if (!*value)
        return;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Theme::Gap);
    Theme::SmallHint(label);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - ImGui::GetStyle().ItemInnerSpacing.y);
    ImGui::TextWrapped("%s", value);
}

static void DrawDetailsOf(const ListItem& item, float height)
{
    const LinkConnect& info = *item.Info;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImGui::GetStyle().WindowPadding);
    // all of it fits, and a tap on it must not take the focus from the list
    ImGui::BeginChild("details", ImVec2(0, height), ImGuiChildFlags_FrameStyle, ImGuiWindowFlags_NoInputs);
    ImGui::PopStyleVar();
    Theme::AlignFirstText();
    ImGui::PushFont(nullptr, Theme::Detail::TitleTextSize);
    ImGui::TextWrapped("%s", info.GetTitle());
    ImGui::PopFont();
    if (strcmp(info.GetTitle(), info.Name) != 0)
        Theme::SmallHint(info.Name);
    if (item.IsRefused())
        Theme::TextColored(Theme::BusyColor, "Needs a newer nx2-imgui");
    else if (!info.HasMenu && info.HasHud)
        ImGui::TextDisabled("HUD only");
    Theme::Separator();
    if (!*info.PluginVersion && !*info.Author && !*info.Repository)
        ImGui::TextDisabled("No details provided.");
    else
    {
        DrawDetail("Version", info.PluginVersion);
        DrawDetail("Author", info.Author);
        DrawDetail("Repository", info.Repository);
    }
    ImGui::EndChild();
}

static void DrawDetails(bool opening)
{
    static constexpr float log_width = 140;
    const auto& items = GetItems(false);
    const LinkConnect* shown = nullptr;
    const auto draw = [&]
    {
        DrawLineAbove();
        if (items.empty())
            return ImGui::TextDisabled("No plugins are running");
        // high enough for a title and a repository with two lines, even with few plugins
        const float height = std::clamp((float)items.size(), 6.0f, ShownDetails) * Theme::RowHeight;
        auto chosen = std::find_if(items.begin(), items.end(), [](const ListItem& item) { return g_DetailsOf == item.Info->Name; });
        if (chosen == items.end())
        {
            chosen = items.begin();
            ImGui::SetNextWindowScroll(ImVec2(0, 0));
        }
        Theme::BeginScrollArea("plugins", ImVec2(DetailsListWidth, height));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        for (auto it = items.begin(); it != items.end(); ++it)
        {
            ImGui::PushID(it->Info);
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            if (Theme::Selectable("##plugin", it == chosen, ImGuiSelectableFlags_SelectOnNav, ImVec2(DetailsListWidth, Theme::RowHeight)))
                chosen = it;
            if (opening && g_LastPage == Page_Log && it == chosen)
                ImGui::FocusItem();
            const char* text = it->IsRefused() ? it->Text : it->Info->PluginVersion;
            const ImU32 color = it == chosen ? Theme::TextColor : it->IsRefused() ? Theme::BusyColor : Theme::DimColor;
            if (ImGui::IsItemVisible())
                Theme::Detail::DrawRowText(pos, 0, Theme::Gap, DetailsListWidth - Theme::Gap, color, it->Info->GetTitle(), text);
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
        Theme::EndScrollArea();
        g_DetailsOf = chosen->Info->Name;
        ImGui::SameLine(0, ImGui::GetStyle().ScrollbarSize);
        DrawDetailsOf(*chosen, height);
        shown = chosen->Info;
    };
    const auto draw_log_button = [&]
    {
        if (!shown || !Theme::ShortcutButton("View log", ImGuiKey_GamepadFaceUp, ImVec2(log_width, 0)))
            return;
        ReadLog(*shown);
        OpenPage(Page_Log);
    };
    if (Theme::Page({ "Plugin details" }, DetailsWidth, draw, "Back", log_width, draw_log_button))
        OpenPage(Page_List);
}

static void DrawLog(bool opening)
{
    const bool goes_back = Theme::Page({ g_Log.Title.c_str(), g_Log.Path.c_str() }, DetailsWidth, [&]
    {
        const ImVec2 size(DetailsWidth, ShownDetails * Theme::RowHeight);
        if (g_Log.Problem)
        {
            ImGui::BeginChild("problem", size, ImGuiChildFlags_FrameStyle);
            Theme::Placeholder(g_Log.Problem);
            return ImGui::EndChild();
        }
        // the d-pad scrolls it right away
        if (opening)
            ImGui::SetNextWindowFocus();
        ImGui::PushFont(nullptr, Theme::SmallTextSize);
        g_Log.View.Draw(g_Log.Text, size, true); // the newest lines are at the end
        ImGui::PopFont();
    });
    if (goes_back)
        OpenPage(Page_Details);
}

// ---- settings

static void DrawHoldChoice(Theme::Settings& rows, MenuSettings& settings)
{
    struct Option
    {
        const char *Name, *Title; // no name for the list
    };
    static constexpr ImGuiKey combo[] = { ImGuiKey_GamepadL2, ImGuiKey_GamepadR2, ImGuiKey_GamepadBack };
    std::vector<Option> options = { { "", "Plugin list" } };
    int index = 0;
    const std::vector<ListItem>& items = GetItems(true);
    Theme::Settings::Hint hint = *settings.HoldPlugin ? "Not running, so C opens the plugin list" : "";
    if (!*settings.HoldPlugin && items.size() == 1 && !items[0].IsRefused())
        hint = { combo, "always opens the list, C the only menu" };
    for (const ListItem& item : items)
    {
        const bool is_chosen = strcmp(item.Info->Name, settings.HoldPlugin) == 0;
        // a refused one can't be chosen, but it can be from before
        if (item.IsRefused() && !is_chosen)
            continue;
        if (is_chosen)
        {
            index = options.size();
            if (item.IsRefused())
                hint = "Needs a newer nx2-imgui, so C opens the list";
            else
                hint = { combo, "still opens the plugin list" };
        }
        options.push_back({ item.Info->Name, item.Info->GetTitle() });
    }
    if (*settings.HoldPlugin && index == 0)
    {
        index = options.size();
        options.push_back({ settings.HoldPlugin, settings.HoldPlugin });
    }
    if (rows.Choice("Hold C to open", &index, options.size(), [&](int i) { return options[i].Title; }, hint))
        settings.SetHoldPlugin(options[index].Name);
}

static void DrawSettings(MenuSettings& settings, const Updater& u, bool opening)
{
    const bool goes_back = Theme::Page({ "Settings" }, Width, [&]
    {
        Theme::Separator();
        Theme::Settings rows(Width);
        int theme = settings.Theme;
        if (rows.Choice("Menu theme", &theme, { "System", "Dark", "Light" }))
            settings.SetTheme((MenuTheme)theme);
        DrawHoldChoice(rows, settings);
        const UpdateStatus status = GetUpdateStatus(u);
        if (rows.Link("Updates", status.Text.c_str(), GetUpdateMark(u)))
        {
            OpenPage(Page_Updates);
            if (u.State == UpdateState_Unknown)
                Updater_Check();
        }
        if (opening && g_LastPage == Page_Updates)
            ImGui::FocusItem();
        if (settings.Error)
            Theme::SmallHint(settings.Error, Width, Theme::ErrorColor);
    });
    if (goes_back)
        OpenPage(Page_List);
}

// ---- updates

// the button is always the same one, so that it keeps the highlight
static bool DrawButton(std::string label, bool is_main, bool can_press = true)
{
    static constexpr ImVec2 size(Width, Theme::ControlHeight);
    // it isn't disabled, or the highlight would go to the next one
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, can_press ? 1 : ImGui::GetStyle().DisabledAlpha);
    label += "###step";
    const bool pressed = is_main ? Theme::MainButton(label.c_str(), size) : Theme::Button(label.c_str(), size);
    ImGui::PopStyleVar();
    return pressed && can_press;
}

static void DrawStep(const Updater& u)
{
    if (!u.Error.empty())
        DrawText(u.Error, Theme::ErrorColor);
    switch (u.State)
    {
    case UpdateState_Available:
        if (!u.Summary.empty())
            DrawText(u.Summary, Theme::TextColor);
        if (DrawButton("Download and install (" + Theme::GetSizeText(u.Size) + ")", true))
            Updater_Install();
        Theme::SmallHint("Updates installed files and keeps your settings.");
        break;
    case UpdateState_Downloading:
    case UpdateState_Installing:
        if (u.State == UpdateState_Downloading)
            Theme::Progress((float)u.Received / u.Size, Width);
        else
            Theme::IndeterminateProgress(Width);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);
        if (DrawButton("Cancel", false, u.State == UpdateState_Downloading))
            Updater_Cancel();
        break;
    case UpdateState_Installed:
    case UpdateState_Restarting:
        if (DrawButton("Restart plugins", true, u.State == UpdateState_Installed))
            Updater_Restart();
        Theme::SmallHint("This closes the menu and stops the FTP server.");
        break;
    default:
        if (DrawButton(!u.Error.empty() ? "Try again" : u.State == UpdateState_Newest ? "Check again" : "Check for updates", false, u.State != UpdateState_Checking))
            Updater_Check();
        break;
    }
}

static void DrawDailySwitch(MenuSettings& settings)
{
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);
    if (Theme::Settings(Width).Switch("Check automatically", settings.ChecksDaily, "On menu open, at most once a day"))
        settings.SetChecksDaily(!settings.ChecksDaily);
    if (settings.Error)
        Theme::SmallHint(settings.Error, Width, Theme::ErrorColor);
}

static void DrawUpdates(const Updater& u, MenuSettings& settings)
{
    const UpdateStatus status = GetUpdateStatus(u);
    const bool goes_back = Theme::Page({ "Version " APP_VERSION, status.Text.c_str(), status.Color }, Width, [&]
    {
        DrawLineAbove();
        DrawStep(u);
        if (u.State <= UpdateState_Available)
            DrawDailySwitch(settings);
    });
    if (goes_back)
        OpenPage(Page_Settings);
}

// ---- a plugin that needs a newer version

static void DrawRefused(const Updater& u)
{
    const UpdateStatus status = GetUpdateStatus(u);
    const bool goes_back = Theme::Page({ g_Refused.GetTitle(), "Needs a newer nx2-imgui", Theme::BusyColor }, Width, [&]
    {
        DrawLineAbove();
        if (u.State == UpdateState_Newest)
            DrawText("No newer version is available.", Theme::DimColor);
        else if (!status.Text.empty())
            DrawText(status.Text, status.Color);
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
}

static void DrawWaiting(const Plugin& plugin)
{
    Theme::AlignFirstText();
    if (plugin.Problem == LinkProblem_NoMemory)
        ImGui::TextWrapped("There isn't enough memory to open %s. Stop another plugin first.", plugin.GetTitle());
    else if (plugin.Problem == LinkProblem_TooLarge)
        ImGui::TextWrapped("The menu for %s is too large to display.", plugin.GetTitle());
    else
        ImGui::TextWrapped("Waiting for %s", plugin.GetTitle());
}

Plugin* Menu_Draw(Plugin* open, MenuSettings& settings, bool* out_goes_back)
{
    const Updater& u = Updater_Update();
    Theme::Push();
    const Page page = open == nullptr ? g_Page : Page_List;
    const bool is_centered = page == Page_List;
    const float top = page == Page_Details || page == Page_Log ? DetailsTop : PageTop;
    ImGui::SetNextWindowPos(ImVec2(640, is_centered ? 360 : top), ImGuiCond_Always, ImVec2(0.5f, is_centered ? 0.5f : 0));
    const bool is_list = open == nullptr && page == Page_List;
    if (is_list)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    }
    ImGui::SetNextWindowContentSize(ImVec2(is_list ? MenuWidth : page == Page_Details || page == Page_Log ? DetailsWidth : Width, 0));
    Theme::Detail::BeginWindow("nx2-imgui", nullptr, ImGuiWindowFlags_NoMove | (is_list ? ImGuiWindowFlags_NoTitleBar : 0));
    const bool opening = std::exchange(g_IsNewPage, false);
    if (opening)
    {
        ImGui::FocusWindow(ImGui::GetCurrentWindow());
        ImGui::NavInitWindow(ImGui::GetCurrentWindow(), true);
    }
    if (open != nullptr)
        DrawWaiting(*open);
    else if (page == Page_Settings)
        DrawSettings(settings, u, opening);
    else if (page == Page_Updates)
        DrawUpdates(u, settings);
    else if (page == Page_Refused)
        DrawRefused(u);
    else if (page == Page_Details)
        DrawDetails(opening);
    else if (page == Page_Log)
        DrawLog(opening);
    else
    {
        DrawMenuHeader();
        open = DrawPlugins(u);
        DrawFooter(u);
    }
    // this can run twice for one press. the other pages have their own
    if (page == Page_List)
        *out_goes_back |= Theme::IsBackPressed();
    Theme::Detail::EndWindow();
    if (is_list)
        ImGui::PopStyleVar(2);
    Theme::Pop();
    return open;
}
