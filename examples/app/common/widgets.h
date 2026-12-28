// what more than one of the examples shows
#pragma once
#include "nx2-imgui/theme.h"
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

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

// fills the rest of the window with a long text. imgui can wrap it too, but would go through all of it for each frame
struct TextView
{
    std::vector<std::string_view> Lines;
    bool                          IsNew = true;

    // call it when the text changes
    void Reset() { *this = {}; }

    void Draw(const std::string& text)
    {
        if (IsNew)
        {
            const ImGuiStyle& style = ImGui::GetStyle();
            Split(text, ImGui::GetContentRegionAvail().x - 2 * style.FramePadding.x - style.ScrollbarSize);
            ImGui::SetNextWindowScroll(ImVec2(0, 0));
            IsNew = false;
        }
        ImGui::BeginChild("Text", ImVec2(), ImGuiChildFlags_FrameStyle);
        ImGuiListClipper clipper;
        clipper.Begin(Lines.size());
        while (clipper.Step())
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
                ImGui::TextUnformatted(Lines[i].data(), Lines[i].data() + Lines[i].size());
        Theme::DragWindow();
        ImGui::EndChild();
    }

    void Split(const std::string& text, float width)
    {
        const char* end = text.data() + text.size();
        for (const char* start = text.data(); start < end;)
        {
            const char* stop = ImGui::GetFont()->CalcWordWrapPosition(ImGui::GetFontSize(), start, end, width);
            Lines.emplace_back(start, stop - start);
            start = std::find_if(stop, end, [](char c) { return c != ' '; });
            if (start < end && *start == '\n')
                start++;
        }
    }
};
