// a graph of how long the game's frames take

#include "imgui.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <algorithm>

static constexpr int Count = 240;
static float g_Times[Count]; // in ms, a ring
static int   g_Next;
static float g_Highest = 50; // in the graph

// a line in the graph, which is the last item, and its text next to it
static void DrawMark(float ms, const char* text)
{
    if (ms >= g_Highest)
        return;
    const float space = ImGui::GetStyle().FramePadding.y;
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    const float pixel = Theme::GetPixelSize(), y = ImFloor((max.y - space - (max.y - min.y - 2 * space) * ms / g_Highest) / pixel) * pixel;
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(ImVec2(min.x, y - pixel), ImVec2(max.x, y + pixel), IM_COL32(110, 210, 130, 120)); // two pixels
    list->AddText(ImVec2(max.x + 8, y - ImGui::GetFontSize() / 2 - 1), Theme::GoodColor, text); // letters are a bit below the middle
}

static void DrawHud()
{
    // this runs for each frame. the time is shorter than one if imgui draws the same picture again, or if the menu just opened
    if (const float ms = ImGui::GetIO().DeltaTime * 1000; ms > 4)
    {
        g_Times[g_Next] = ms;
        g_Next = (g_Next + 1) % Count;
    }
    float sum = 0;
    int count = 0;
    for (const float ms : g_Times)
    {
        sum += ms;
        count += ms > 0;
    }
    const float average = sum / std::max(count, 1), longest = *std::max_element(g_Times, g_Times + Count);

    Theme::BeginHud("Frame times hud", 0, 0);
    ImGui::Text("Average %5.1f ms   Longest %5.1f ms", average, longest);
    ImGui::PushStyleColor(ImGuiCol_PlotLines, IM_COL32_WHITE);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, Theme::ControlRadius);
    ImGui::PlotLines("##times", g_Times, Count, g_Next, nullptr, 0, g_Highest, ImVec2(494, 160));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    DrawMark(1000 / 60.0f, "60 fps");
    DrawMark(1000 / 30.0f, "30 fps");
    ImGui::SameLine(0, 8);
    ImGui::Dummy(ImGui::CalcTextSize("60 fps"));
    Theme::EndHud();
}

static void DrawMenu()
{
    ImGui::SetNextWindowPos(ImVec2(16, 236), ImGuiCond_Once);
    Theme::BeginWindow("Frame Times");
    bool is_shown = Overlay_IsHudShown();
    Theme::Settings rows(552); // as wide as the graph
    if (rows.Switch("Show the graph", &is_shown))
        Overlay_SetHudShown(is_shown);
    ImGui::BeginDisabled(!is_shown);
    rows.Slider("Highest time", &g_Highest, 20, 100, "%3.0f ms");
    ImGui::EndDisabled();
    Theme::EndWindow();
}

int main() { return Overlay_Run({ .OnDrawMenu = DrawMenu, .OnDrawHud = DrawHud, .HudIntervalMs = 1 }); }
