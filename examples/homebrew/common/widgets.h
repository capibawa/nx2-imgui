// what more than one of the examples shows
#pragma once
#include "imgui.h"
#include <algorithm>
#include <iterator>
#include <stdint.h>
#include <stdio.h>
#include <string>
#include <string_view>
#include <vector>

// like 1.5 MB
static inline std::string GetSizeText(uint64_t size)
{
    static constexpr const char* units[] = { "B", "KB", "MB", "GB", "TB" };
    double value = size;
    size_t unit = 0;
    for (; value >= 1024 && unit + 1 < std::size(units); unit++)
        value /= 1024;
    char text[32];
    snprintf(text, sizeof(text), "%.*f %s", unit == 0 ? 0 : 1, value, units[unit]);
    return text;
}

// for the window that is being drawn. on its own imgui only scrolls with the bar, which is small for a finger
static inline void ScrollWithFinger()
{
    if (ImGui::IsWindowHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetIO().MouseDelta.y);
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
            Split(text, ImGui::GetContentRegionAvail().x - 2 * style.WindowPadding.x - style.ScrollbarSize);
            ImGui::SetNextWindowScroll(ImVec2(0, 0));
            IsNew = false;
        }
        ImGui::BeginChild("Text", ImVec2(), ImGuiChildFlags_Borders);
        ImGuiListClipper clipper;
        clipper.Begin(Lines.size());
        while (clipper.Step())
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
                ImGui::TextUnformatted(Lines[i].data(), Lines[i].data() + Lines[i].size());
        ScrollWithFinger();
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
