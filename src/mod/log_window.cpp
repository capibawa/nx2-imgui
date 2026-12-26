// shows what was logged. runs only on the thread that draws the windows
#include "../common/list_search.h"
#include "imgui.h"
#include "log.h"
#include "nx2-imgui/mod.h"
#include "nx2-imgui/theme.h"

static u64             g_Position, g_Cleared; // of the last line that was read, and when the log was cleared
static ImVector<u64>   g_Shown;               // positions of the lines that the filter lets through
static ListSearch      g_Search;
static ImGuiTextFilter g_Filter;
static bool            g_AutoScroll = true;
static float           g_LastScroll;
static ImGuiWindow*    g_List;                // null before it was drawn

static bool ReadLine(u64 position, LogLine& line)
{
    u64 next = position;
    return Log_Read(next, line) && next == position + 1;
}

static void AddNewLines()
{
    LogLine line;
    // other threads can be faster than this one
    for (u64 i = 0; i < MaxLogLines && Log_Read(g_Position, line); i++)
        if (g_Filter.PassFilter(line.Text))
            g_Shown.push_back(g_Position - 1);
}

// those that new ones replaced. call it before the list, then the lines that one reads stay where they are
static void RemoveOldLines()
{
    int count = 0;
    while (count < g_Shown.Size && g_Shown[count] + MaxLogLines < g_Position)
        count++;
    if (count == 0)
        return;
    g_Shown.erase(g_Shown.begin(), g_Shown.begin() + count);
    if (g_AutoScroll || g_List == nullptr)
        return;
    const float height = count * ImGui::GetTextLineHeightWithSpacing();
    g_List->Scroll.y = ImMax(g_List->Scroll.y - height, 0.0f);
    // where the stick scrolls to
    if (g_List->ScrollTarget.y != FLT_MAX)
        g_List->ScrollTarget.y -= height;
    g_LastScroll -= height;
}

static void DrawTools(float width)
{
    static constexpr float clear_width = 100;
    const float check_width = ControlHeight + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize("Auto-scroll").x;
    const float x = ImGui::GetCursorPosX(), search_width = width - check_width - clear_width - 2 * Gap;
    ListSearch_Draw(g_Search, "Filter, such as open or -.bin", search_width);
    if (strcmp(g_Search.Text, g_Filter.InputBuf) != 0)
    {
        strcpy(g_Filter.InputBuf, g_Search.Text);
        g_Filter.Build();
        g_Shown.clear();
        g_Position = g_Cleared;
        g_LastScroll = 0; // it goes to the top, but nobody scrolled up
    }
    ImGui::SameLine(x + search_width + Gap);
    if (ThemeCheckbox("Auto-scroll", &g_AutoScroll) && !g_AutoScroll)
        g_LastScroll = FLT_MAX; // or the last new line scrolls to the end now, and that would turn it on again
    ImGui::SameLine();
    if (ImGui::Button("Clear", ImVec2(clear_width, ControlHeight)))
    {
        g_Cleared = g_Position;
        g_Shown.clear();
    }
}

// scrolling up stops it, and scrolling to the end starts it again
static void UpdateAutoScroll()
{
    const float y = ImGui::GetScrollY(), end = ImGui::GetScrollMaxY();
    if (y < g_LastScroll && y < end)
        g_AutoScroll = false;
    else if (y > g_LastScroll && y >= end)
        g_AutoScroll = true;
    g_LastScroll = y;
}

static void DrawLines()
{
    const float time_width = ImGui::CalcTextSize("00000.00").x;
    ImGuiListClipper clipper;
    clipper.Begin(g_Shown.Size, ImGui::GetTextLineHeightWithSpacing());
    while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
        {
            LogLine line;
            char time[32] = "";
            if (ReadLine(g_Shown[i], line))
                snprintf(time, sizeof(time), "%.2f", line.Ns / 1e9);
            else
                line.Text[0] = 0; // replaced just now
            const float x = ImGui::GetCursorPosX();
            ImGui::SetCursorPosX(x + time_width - ImGui::CalcTextSize(time).x);
            ImGui::TextDisabled("%s", time);
            ImGui::SameLine(x + time_width + Gap);
            ImGui::TextUnformatted(line.Text);
        }
    if (g_AutoScroll)
        ImGui::SetScrollHereY(1);
    if (g_Shown.empty())
        ImGui::TextDisabled(g_Position == g_Cleared ? "Nothing logged yet" : "Nothing found");
}

static void DrawCount()
{
    char text[64];
    const int all = (int)ImMin(g_Position - g_Cleared, MaxLogLines);
    if (g_Filter.IsActive())
        snprintf(text, sizeof(text), "%d of %d lines", g_Shown.Size, all);
    else
        snprintf(text, sizeof(text), all == 1 ? "%d line" : "%d lines", all);
    SmallHint(text);
}

void Mod_ShowLogWindow(bool* open)
{
    PushTheme();
    ImGui::SetNextWindowSize(ImVec2(900, 516), ImGuiCond_FirstUseEver);
    ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, ImGui::GetStyle().WindowPadding.x);
    const bool is_shown = ImGui::Begin("Log", open);
    ImGui::PopStyleVar();
    if (is_shown)
    {
        DrawTools(ImGui::GetContentRegionAvail().x);
        AddNewLines();
        RemoveOldLines();
        // above the first line, there is only the space below the one before it
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Gap, ImGui::GetStyle().ItemSpacing.y));
        ImGui::BeginChild("lines", ImVec2(0, -SmallText - ImGui::GetStyle().ItemSpacing.y), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
        ImGui::PopStyleVar();
        g_List = ImGui::GetCurrentWindow();
        UpdateAutoScroll();
        DrawLines();
        ImGui::EndChild();
        ImGui::SetItemDefaultFocus();
        DrawCount();
    }
    ImGui::End();
    PopTheme();
}
