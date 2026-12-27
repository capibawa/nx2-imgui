#include "menu.h"
#include "nx2-imgui/theme.h"
#include "updater.h"
#include <algorithm>
#include <strings.h>
#include <utility>

static constexpr float Width = 480, ButtonWidth = 104, ListButtonHeight = 44, ShownButtons = 9.5f; // half of one shows that there are more
// in the middle, its buttons would move with each step. a list of 5 starts here too
static constexpr float UpdatesTop = 166;

static bool g_ShowsUpdates;
static bool g_IsNewPage; // the highlight is still where it was on the other one
static bool g_WasUpdates; // the last one, so the version gets the highlight back
static bool g_WasOpened;
static std::string g_LastPlugin; // that was chosen. it gets the highlight back the next time

static std::string GetPercent(const Updater& u) { return std::to_string(std::min<size_t>(u.Received * 100 / u.Size, 100)) + "%"; }

// with space for a highlight
static void DrawLineAbove()
{
    Separator();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);
}

// a button with a text on the right, and an arrow
static bool DrawListButton(const char* title, const char* text, ImU32 text_color, float width)
{
    const bool chosen = ImGui::Button(title, ImVec2(width, ListButtonHeight)) && !WasDragged();
    DragList();
    const float size = ImGui::GetFontSize();
    const ImVec2 start = ImGui::GetItemRectMin(), end = ImGui::GetItemRectMax();
    const float y = end.y - (ListButtonHeight + size) / 2, arrow = end.x - Gap - size;
    // letters are a bit below the middle of their line
    ImGui::RenderArrow(ImGui::GetWindowDrawList(), ImVec2(arrow, y + 2 * GetPixelSize()), DimColor, ImGuiDir_Right);
    // the title is more important
    const float text_start = start.x + ImGui::GetStyle().FramePadding.x + ImGui::CalcTextSize(title).x + 2 * Gap;
    const ImVec2 pos(std::max(arrow - Gap / 2 - ImGui::CalcTextSize(text).x, text_start), y), text_end(arrow - Gap / 2, end.y);
    if (pos.x >= text_end.x)
        return chosen;
    ImGui::PushStyleColor(ImGuiCol_Text, text_color);
    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, text_end, text_end.x, text, text + strlen(text), nullptr);
    ImGui::PopStyleColor();
    return chosen;
}

static Plugin* DrawPlugins()
{
    Plugin* plugins[MaxPlugins];
    int count = 0;
    for (Plugin& plugin : g_Plugins)
        if (plugin.HasMenu())
            plugins[count++] = &plugin;
    if (count == 0)
    {
        AlignFirstText();
        ImGui::Text("No plugin with a menu is running");
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);
        return nullptr;
    }
    // the order that they connect in changes when one is restarted
    std::sort(plugins, plugins + count, [](const Plugin* a, const Plugin* b) { return strcasecmp(a->GetTitle(), b->GetTitle()) < 0; });

    Plugin* chosen = nullptr;
    const float spacing = ImGui::GetStyle().ItemSpacing.y;
    ImGui::BeginChild("list", ImVec2(Width, std::min((float)count, ShownButtons) * (ListButtonHeight + spacing) - spacing), ImGuiChildFlags_NavFlattened);
    for (int i = 0; i < count; i++)
    {
        ImGui::PushID(plugins[i]);
        if (DrawListButton(plugins[i]->GetTitle(), plugins[i]->Summary, DimColor, Width - GetScrollbarSpace(count, ShownButtons)))
            chosen = plugins[i];
        if (g_WasOpened && g_LastPlugin == plugins[i]->Info.Name)
            ImGui::FocusItem();
        ImGui::PopID();
    }
    ImGui::EndChild();
    g_WasOpened = false;
    if (chosen != nullptr)
        g_LastPlugin = chosen->Info.Name;
    return chosen;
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

static std::string GetPageText(const Updater& u, ImU32* color)
{
    *color = GoodColor;
    switch (u.State)
    {
    case UpdateState_Newest:      return "Up to date";
    case UpdateState_Available:   return u.Version + " is available";
    case UpdateState_Installed:   return u.Version + " is installed";
    default: break;
    }
    *color = BusyColor;
    switch (u.State)
    {
    case UpdateState_Checking:    return "Checking for updates...";
    case UpdateState_Downloading: return "Downloading " + u.Version + " (" + GetPercent(u) + ")";
    case UpdateState_Installing:  return "Installing " + u.Version + "...";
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
    const std::string text = GetPageText(u, &color);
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

// ----

void Menu_Open()
{
    g_IsNewPage = g_WasOpened = true;
    g_ShowsUpdates = false;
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
    const bool shows_updates = open == nullptr && g_ShowsUpdates;
    ImGui::SetNextWindowPos(ImVec2(640, shows_updates ? UpdatesTop : 360), ImGuiCond_Always, ImVec2(0.5f, shows_updates ? 0 : 0.5f));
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
    else
    {
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0, 0.5f));
        open = DrawPlugins();
        DrawVersion(u);
        ImGui::PopStyleVar();
    }
    ImGui::End();
    PopTheme();
    return open;
}
