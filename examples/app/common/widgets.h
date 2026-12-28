// what more than one of the examples shows
#pragma once
#include "nx2-imgui/theme.h"
#include "text_view.h"

// the same place and size for all that show a lot. ends with Theme::EndWindow()
static inline void BeginLargeWindow(const char* title)
{
    ImGui::SetNextWindowPos(ImVec2(160, 40));
    ImGui::SetNextWindowSize(ImVec2(960, 640));
    Theme::BeginWindow(title, nullptr, ImGuiWindowFlags_NoMove);
}

// fills the rest of the window. in the middle of it is what to do first, or what went wrong
static inline void DrawPlaceholder(const char* text, ImU32 color = Theme::DimColor)
{
    ImGui::BeginChild("Placeholder", ImVec2(), ImGuiChildFlags_FrameStyle | ImGuiChildFlags_NavFlattened);
    Theme::Placeholder(text, color);
    ImGui::EndChild();
}
