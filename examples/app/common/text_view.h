#pragma once
#include "nx2-imgui/theme/window.h"
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

// shows a long text in the current font. imgui can wrap it too, but would go through all of it for each frame
struct TextView
{
    std::vector<std::string_view> Lines;
    bool                          IsNew = true;

    // call it when the text changes
    void Reset() { *this = {}; }

    // without a size, it fills the rest of the window. from_end starts at the last line
    void Draw(const std::string& text, ImVec2 size = ImVec2(), bool from_end = false)
    {
        const bool was_new = IsNew;
        if (IsNew)
        {
            const ImGuiStyle& style = ImGui::GetStyle();
            Split(text, ImGui::GetContentRegionAvail().x - 2 * style.FramePadding.x - style.ScrollbarSize);
            ImGui::SetNextWindowScroll(ImVec2(0, 0));
            IsNew = false;
        }
        ImGui::BeginChild("Text", size, ImGuiChildFlags_FrameStyle);
        ImGuiListClipper clipper;
        clipper.Begin(Lines.size());
        while (clipper.Step())
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
                ImGui::TextUnformatted(Lines[i].data(), Lines[i].data() + Lines[i].size());
        if (was_new && from_end)
            ImGui::SetScrollHereY(1);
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
