// for the plugins in plugins/
#pragma once
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme/lists.h"

namespace Bundled
{
inline OverlayInfo Info(const char* name, const char* title, void (*draw)())
{
    return { .Name = name, .OnDrawMenu = draw, .Title = title, .Version = APP_VERSION,
             .Author = "capibawa", .Repository = "github.com/capibawa/nx2-imgui" };
}

// in the middle of the screen. with shown_rows, that is where a page with a list of so many rows is, and all lower ones start as
// high as it does. otherwise the back button would move from page to page
inline bool BeginListWindow(const char* title, float width, float shown_rows = 0)
{
    static constexpr float around_list = 194; // at most: the title, the header, the footer and the space between them
    const float highest = shown_rows * Theme::RowHeight + around_list;
    ImGuiWindow* window = ImGui::FindWindowByName(title);
    const bool is_lower = shown_rows > 0 && (window == nullptr || ImGui::CalcWindowNextAutoFitSize(window).y <= highest);
    // with an odd width, a centered window would start at half a pixel
    const auto make_even = [](ImGuiSizeCallbackData* data) { data->DesiredSize.x = ImCeil(data->DesiredSize.x / 2) * 2; };
    const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(ImVec2(center.x, is_lower ? center.y - highest / 2 : center.y), ImGuiCond_Always, ImVec2(0.5f, is_lower ? 0 : 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width + 2 * Theme::WindowPadding, 0), ImVec2(FLT_MAX, FLT_MAX), make_even);
    return Theme::BeginWindow(title, nullptr, ImGuiWindowFlags_NoMove);
}

// for a new page, or the focus would stay at a button that is gone. call it before the page is drawn
inline void FocusFirstItem()
{
    ImGui::FocusWindow(ImGui::GetCurrentWindow());
    ImGui::NavInitWindow(ImGui::GetCurrentWindow(), true);
}

// is_first_page is from before it was drawn, or b on another page would leave both
inline void EndWindow(bool is_first_page = true)
{
    if (is_first_page && Theme::IsBackPressed())
        Overlay_GoBack();
    Theme::EndWindow();
}
}
