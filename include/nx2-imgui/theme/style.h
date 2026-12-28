#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string>

namespace Theme
{
// Even coordinates stay on whole pixels at 1080p.
inline constexpr float RowHeight = 60, ControlHeight = 40, Gap = 12, WindowPadding = 16;
inline constexpr float RowPadding = 10; // from what is in a row to the sides of its highlight
inline constexpr float ControlRadius = 6;
inline constexpr float SmallTextSize = 16;

inline constexpr ImU32 AccentColor = IM_COL32(103, 186, 255, 255);
inline constexpr ImU32 HighlightColor = IM_COL32(32, 59, 86, 255);
inline constexpr ImU32 MainColor = IM_COL32(40, 100, 180, 255);
inline constexpr ImU32 MainHoveredColor = IM_COL32(55, 120, 205, 255);
inline constexpr ImU32 MainActiveColor = IM_COL32(30, 85, 155, 255);
inline constexpr ImU32 ButtonColor = IM_COL32(62, 66, 76, 255);
inline constexpr ImU32 ErrorColor = IM_COL32(255, 130, 110, 255);
inline constexpr ImU32 GoodColor = IM_COL32(110, 210, 130, 255);
inline constexpr ImU32 BusyColor = IM_COL32(240, 190, 90, 255);
inline constexpr ImU32 DimColor = IM_COL32(174, 183, 198, 255);
inline constexpr ImU32 LineColor = IM_COL32(255, 255, 255, 25);

inline float GetPixelSize() { return 1 / ImGui::GetIO().DisplayFramebufferScale.y; }

// not for plugins. what's in here can change with each version
namespace Detail
{
inline constexpr float MenuTextSize = 18, TitleTextSize = 24, WindowRadius = 10;
inline constexpr float HandleSize = 20; // of a slider, and the shortest one of a scrollbar
inline constexpr ImU32 MenuColor = IM_COL32(16, 18, 22, 255);
inline constexpr ImU32 PanelColor = IM_COL32(27, 30, 36, 255);
inline constexpr ImU32 FieldColor = IM_COL32(8, 10, 13, 255);
inline constexpr ImU32 OutlineColor = IM_COL32(120, 124, 132, 255); // clear on the dark gray of the home menu too

struct StyleColor { ImGuiCol Id; ImU32 Color; };
inline constexpr StyleColor Colors[] =
{
    { ImGuiCol_WindowBg, MenuColor },
    { ImGuiCol_PopupBg, MenuColor },
    { ImGuiCol_TitleBg, PanelColor },
    { ImGuiCol_TitleBgActive, PanelColor },
    { ImGuiCol_TitleBgCollapsed, PanelColor },
    { ImGuiCol_Border, OutlineColor },
    { ImGuiCol_Text, IM_COL32_WHITE },
    { ImGuiCol_TextDisabled, DimColor },
    { ImGuiCol_Separator, LineColor },
    { ImGuiCol_NavCursor, AccentColor },
    { ImGuiCol_Button, ButtonColor },
    { ImGuiCol_ButtonHovered, HighlightColor },
    { ImGuiCol_ButtonActive, MainActiveColor },
    { ImGuiCol_FrameBg, PanelColor },
    { ImGuiCol_FrameBgHovered, HighlightColor },
    { ImGuiCol_FrameBgActive, MainActiveColor },
    { ImGuiCol_CheckMark, IM_COL32_WHITE },
    { ImGuiCol_CheckboxSelectedBg, MainColor },
    { ImGuiCol_SliderGrab, AccentColor },
    { ImGuiCol_SliderGrabActive, IM_COL32_WHITE },
    { ImGuiCol_ScrollbarBg, 0 },
    { ImGuiCol_ScrollbarGrab, DimColor },
    { ImGuiCol_ScrollbarGrabHovered, IM_COL32_WHITE },
    { ImGuiCol_ScrollbarGrabActive, AccentColor },
    { ImGuiCol_Header, MainColor },
    { ImGuiCol_HeaderHovered, HighlightColor },
    { ImGuiCol_HeaderActive, MainActiveColor },
    { ImGuiCol_PlotHistogram, MainColor },
    { ImGuiCol_TableHeaderBg, 0 }, // a gray bar looks like a control
};
}

// colors and sizes for imgui's own controls. BeginWindow() does it already, so it's only needed for what is outside of that
inline void Push()
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 2 * GetPixelSize());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(WindowPadding, WindowPadding));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 10));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Gap, 8));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(Gap, 4)); // or a highlight touches the label next to it
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ControlRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, Detail::WindowRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, Detail::WindowRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, WindowPadding);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarPadding, (WindowPadding - 4) / 2); // what can be touched is wider than what is visible
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, Detail::HandleSize);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 4.0f);
    for (const auto& entry : Detail::Colors)
        ImGui::PushStyleColor(entry.Id, entry.Color);
}

inline void Pop()
{
    ImGui::PopStyleColor(IM_COUNTOF(Detail::Colors));
    ImGui::PopStyleVar(13);
}

// letters start a bit below the top of their line. without this, the space above them looks larger than the one at the bottom
inline void AlignFirstText() { ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 4); }

inline void DrawStatusDot(ImVec2 center, ImU32 color)
{
    ImGui::GetWindowDrawList()->AddCircleFilled(center, 4, ImGui::GetColorU32(color));
}

inline void DrawChevron(ImVec2 center, bool highlighted)
{
    const ImVec2 points[] = { ImVec2(center.x - 3, center.y - 5), ImVec2(center.x + 2, center.y), ImVec2(center.x - 3, center.y + 5) };
    ImGui::GetWindowDrawList()->AddPolyline(points, IM_COUNTOF(points), ImGui::GetColorU32(highlighted ? AccentColor : DimColor), 2);
}

// like ImGui::TextColored(), but with a color from here
inline void TextColored(ImU32 color, const char* format, ...) IM_FMTARGS(2);
inline void TextColored(ImU32 color, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    ImGui::TextColoredV(ImGui::ColorConvertU32ToFloat4(color), format, args);
    va_end(args);
}

// an explanation. long ones get more lines
inline void SmallHint(const char* text)
{
    ImGui::PushFont(nullptr, SmallTextSize);
    ImGui::PushStyleColor(ImGuiCol_Text, DimColor);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// two pixels thick, from pos down
inline void DrawLine(ImVec2 pos, float width)
{
    ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + 2 * GetPixelSize()), LineColor);
}

// imgui's own is thinner than those between rows, and at least 1 high, which would move everything below it by half a pixel
inline void Separator()
{
    DrawLine(ImGui::GetCursorScreenPos(), ImGui::GetContentRegionAvail().x);
    ImGui::Dummy(ImVec2(0, 0));
}

inline std::string GetSizeText(uint64_t size)
{
    char text[32];
    if (size < 1000000)
        snprintf(text, sizeof(text), "%.1f KB", size / 1e3);
    else
        snprintf(text, sizeof(text), size < 1000000000 ? "%.1f MB" : "%.2f GB", size < 1000000000 ? size / 1e6 : size / 1e9);
    return text;
}
}
