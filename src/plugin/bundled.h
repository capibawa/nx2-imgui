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

inline bool BeginListWindow(const char* title, float width)
{
    // with an odd width, a centered window would start at half a pixel
    const auto make_even = [](ImGuiSizeCallbackData* data) { data->DesiredSize.x = ImCeil(data->DesiredSize.x / 2) * 2; };
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width + 2 * Theme::WindowPadding, 0), ImVec2(FLT_MAX, FLT_MAX), make_even);
    return Theme::BeginWindow(title, nullptr, ImGuiWindowFlags_NoMove);
}

// is_first_page is from before it was drawn, or b on another page would leave both
inline void EndWindow(bool is_first_page = true)
{
    if (is_first_page && Theme::IsBackPressed())
        Overlay_GoBack();
    Theme::EndWindow();
}
}
