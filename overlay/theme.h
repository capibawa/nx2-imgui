// how the host and our plugins look, and what fingers need.
// positions and sizes have to be even, so that they are whole pixels at 1080p
#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <string.h>

static constexpr float RowHeight = 60, ControlHeight = 40, Gap = 12, SmallText = 16;
static constexpr float RowSpace = 6; // from what is in a row to its highlight

static constexpr ImU32 MainColor = IM_COL32(40, 100, 180, 255);
static constexpr ImU32 MainHoveredColor = IM_COL32(55, 120, 205, 255);
static constexpr ImU32 MainActiveColor = IM_COL32(30, 85, 155, 255);
static constexpr ImU32 ButtonColor = IM_COL32(62, 66, 76, 255);
static constexpr ImU32 ButtonHoveredColor = IM_COL32(78, 83, 96, 255);
static constexpr ImU32 ErrorColor = IM_COL32(255, 130, 110, 255);
static constexpr ImU32 GoodColor = IM_COL32(110, 210, 130, 255);
static constexpr ImU32 BusyColor = IM_COL32(240, 190, 90, 255);
static constexpr ImU32 DimColor = IM_COL32(255, 255, 255, 150);
static constexpr ImU32 LineColor = IM_COL32(255, 255, 255, 25);

static inline float GetPixelSize() { return 1 / ImGui::GetIO().DisplayFramebufferScale.y; }

static inline void PushTheme()
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, GetPixelSize());
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, GetPixelSize());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 16));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 10));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Gap, 8));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 12.0f);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, DimColor);
    ImGui::PushStyleColor(ImGuiCol_Separator, LineColor);
    ImGui::PushStyleColor(ImGuiCol_Button, ButtonColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ButtonHoveredColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(50, 53, 62, 255));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(44, 47, 54, 255));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(50, 53, 62, 255));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, IM_COL32_WHITE);
    ImGui::PushStyleColor(ImGuiCol_CheckboxSelectedBg, MainColor);
    // the main one is hard to see on the dark frame
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImGui::GetStyleColorVec4(ImGuiCol_NavCursor));
    ImGui::PushStyleColor(ImGuiCol_Header, MainColor);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, MainHoveredColor);
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, MainActiveColor);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, MainColor);
}

static inline void PopTheme()
{
    ImGui::PopStyleColor(14);
    ImGui::PopStyleVar(9);
}

// letters start a bit below the top of their line. without this, the space above them looks larger than the one at the bottom
static inline void AlignFirstText() { ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 4); }

// for what one most likely wants to do
static inline bool MainButton(const char* label, ImVec2 size)
{
    ImGui::PushStyleColor(ImGuiCol_Button, MainColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, MainHoveredColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, MainActiveColor);
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(3);
    return pressed;
}

static inline void SmallHint(const char* text)
{
    ImGui::PushFont(nullptr, SmallText);
    ImGui::PushStyleColor(ImGuiCol_Text, DimColor);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// imgui's own is at least 1 high, which would move everything below it by half a pixel
static inline void Separator() { ImGui::SeparatorEx(ImGuiSeparatorFlags_Horizontal, GetPixelSize()); }

// two pixels thick, from pos down
static inline void DrawLine(ImVec2 pos, float width)
{
    ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + 2 * GetPixelSize()), LineColor);
}

// a name and a smaller text below it, from start to end of a row
static inline void DrawRowText(ImVec2 pos, float width, float start, float end, ImU32 color, const char* name, const char* text)
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 name_pos(pos.x + start, pos.y + 9), name_end(pos.x + end, pos.y + RowHeight);
    DrawLine(pos, width);
    ImGui::RenderTextEllipsis(list, name_pos, name_end, name_end.x, name, name + strlen(name), nullptr); // or it would end at a ##
    ImGui::PushFont(nullptr, SmallText);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::RenderTextEllipsis(list, ImVec2(name_pos.x, pos.y + 33), name_end, name_end.x, text, text + strlen(text), nullptr);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// call it after an item, then the list can be dragged by it. imgui itself only has the scrollbar
static inline void DragList()
{
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetIO().MouseDelta.y);
}

// the finger that let go of an item just now dragged the list, and didn't tap
static inline bool WasDragged()
{
    const ImGuiIO& io = ImGui::GetIO();
    return ImGui::IsMouseReleased(ImGuiMouseButton_Left) && io.MouseDragMaxDistanceSqr[0] >= io.MouseDragThreshold * io.MouseDragThreshold;
}

// when the item that has the focus is gone, but comes back. otherwise the first one gets it
static inline void KeepFocus() { ImGui::GetCurrentContext()->NavIdIsAlive = true; }

// what a list needs in addition to its rows
static inline float GetScrollbarSpace(float rows, float shown_rows) { return rows > shown_rows ? Gap + ImGui::GetStyle().ScrollbarSize : 0; }

// for rows of RowHeight
static inline void BeginList(const char* name, float width, int rows, float shown_rows)
{
    // ends at the buttons of the last row, the window has its own space below them
    const float height = rows * RowHeight - (RowHeight - ControlHeight) / 2;
    ImGui::SetNextWindowContentSize(ImVec2(0, height));
    ImGui::BeginChild(name, ImVec2(width, std::min(height, shown_rows * RowHeight)), ImGuiChildFlags_NavFlattened);
    // highlights are a bit wider than the list, and the one of the last row is lower
    const ImRect clip = ImGui::GetCurrentWindow()->ClipRect;
    ImGui::PushClipRect(ImVec2(clip.Min.x - RowSpace, clip.Min.y), ImVec2(clip.Max.x + RowSpace, clip.Max.y + RowSpace), false);
}

static inline void EndList()
{
    ImGui::PopClipRect();
    ImGui::EndChild();
}
