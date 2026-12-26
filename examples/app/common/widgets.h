// what more than one of the examples shows
#pragma once
#include "nx2-imgui/theme.h"
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

// the same place and size for all that show a lot
static inline void BeginLargeWindow(const char* title)
{
    ImGui::SetNextWindowPos(ImVec2(160, 40));
    ImGui::SetNextWindowSize(ImVec2(960, 640));
    ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, ImGui::GetStyle().WindowPadding.x); // the title starts where the content does
    ImGui::Begin(title, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);
    ImGui::PopStyleVar();
}

// for the window that is being drawn. on its own imgui only scrolls with the bar, which is small for a finger
static inline void ScrollWithFinger()
{
    if (ImGui::IsWindowHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetIO().MouseDelta.y);
}

// the text stands at the right side of the window, after a bar that leaves text_width for it. a negative part goes round and round
static inline void DrawProgress(float part, float text_width, const std::string& text)
{
    ImGui::ProgressBar(part, ImVec2(-text_width - ImGui::GetStyle().ItemSpacing.x, 0), "");
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(text.c_str()).x);
    ImGui::TextUnformatted(text.c_str());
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
