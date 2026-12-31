#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include <stdint.h>

namespace Theme
{
// even numbers are whole pixels at 1080p
inline constexpr float RowHeight = 60, ControlHeight = 40, Gap = 12, WindowPadding = 20;
inline constexpr float RowPadding = 10; // between a row's content and the sides of its highlight
inline constexpr float ControlRadius = 10;
inline constexpr float SmallTextSize = 16;

namespace Detail
{
inline bool g_WantsLight;
inline int g_PushCount; // 0 outside of windows with the theme. what is drawn there stays dark, like huds
}

// a color for the dark and one for the light theme. converts to the ImU32 of the current theme, so don't store that
struct Color
{
    ImU32 Dark, Light;
    operator ImU32() const { return Detail::g_WantsLight && Detail::g_PushCount > 0 ? Light : Dark; }
};

// only for apps, plugins use the theme of the menu. not between Push() and Pop()
inline void SetLight(bool light) { Detail::g_WantsLight = light; }

inline constexpr Color TextColor = { IM_COL32_WHITE, IM_COL32(28, 31, 36, 255) };
// blue text, and icons made of lines. MainColor is for everything that is filled
inline constexpr Color AccentColor = { IM_COL32(103, 186, 255, 255), IM_COL32(0, 93, 187, 255) };
inline constexpr Color EditedColor = { IM_COL32(210, 190, 255, 255), IM_COL32(87, 53, 159, 255) };
inline constexpr Color HighlightColor = { IM_COL32(33, 54, 79, 255), IM_COL32(224, 238, 253, 255) };
// what is on, chosen or the main button. text on these three is always white
inline constexpr Color MainColor = { IM_COL32(44, 108, 196, 255), IM_COL32(24, 106, 201, 255) };
inline constexpr Color MainHoveredColor = { IM_COL32(50, 118, 206, 255), IM_COL32(14, 90, 180, 255) };
inline constexpr Color MainActiveColor = { IM_COL32(32, 88, 164, 255), IM_COL32(10, 74, 150, 255) };
inline constexpr Color ButtonColor = { IM_COL32(52, 56, 66, 255), IM_COL32(222, 227, 234, 255) };
inline constexpr Color ErrorColor = { IM_COL32(255, 130, 110, 255), IM_COL32(180, 34, 24, 255) };
inline constexpr Color GoodColor = { IM_COL32(110, 210, 130, 255), IM_COL32(15, 110, 48, 255) };
inline constexpr Color BusyColor = { IM_COL32(240, 190, 90, 255), IM_COL32(136, 80, 0, 255) };
inline constexpr Color DimColor = { IM_COL32(162, 170, 185, 255), IM_COL32(84, 92, 106, 255) };
inline constexpr Color LineColor = { IM_COL32(255, 255, 255, 20), IM_COL32(0, 0, 0, 18) };

inline float GetPixelSize() { return 1 / ImGui::GetIO().DisplayFramebufferScale.y; }

// internal, can change in each version
namespace Detail
{
inline constexpr float MenuTextSize = 18, TitleTextSize = 24, WindowRadius = 16;
inline constexpr float TitleHeight = 52, TitleSpace = 8; // of a window's title, and the space between it and the contents
inline constexpr float LetterOffset = 1; // letters are a bit below the middle of their line
inline constexpr float HandleSize = 20;  // of sliders, and the smallest one of scrollbars
inline constexpr Color MenuColor = { IM_COL32(19, 21, 26, 255), IM_COL32(252, 252, 253, 255) };
inline constexpr Color PanelColor = { IM_COL32(27, 30, 36, 255), IM_COL32(243, 245, 248, 255) };
inline constexpr Color FieldColor = { IM_COL32(36, 40, 48, 255), IM_COL32(232, 236, 242, 255) };
inline constexpr Color OffColor = { IM_COL32(78, 84, 98, 255), IM_COL32(128, 137, 152, 255) }; // what is off or empty: switches, sliders and thin progress bars. also the scrollbar of a list without the focus
inline constexpr Color HandleOffColor = { IM_COL32(196, 202, 213, 255), IM_COL32_WHITE }; // the handle of a switch that is off
inline constexpr Color HeldColor = { IM_COL32(25, 44, 67, 255), IM_COL32(205, 227, 250, 255) }; // for everything but blue buttons
inline constexpr Color ChosenColor = { MainColor.Dark, IM_COL32(178, 211, 245, 255) }; // the selected line of a list
inline constexpr Color ChosenHoveredColor = { MainHoveredColor.Dark, IM_COL32(155, 197, 240, 255) };
inline constexpr ImU32 MainTextColor = IM_COL32_WHITE, MainIconColor = IM_COL32(225, 235, 250, 255); // on blue
inline constexpr Color ControlEdgeColor = { IM_COL32(112, 119, 134, 255), OffColor.Light }; // of empty checkboxes, and in the light theme of the handle of sliders
inline constexpr Color EdgeColor = { IM_COL32(50, 54, 64, 255), IM_COL32(214, 218, 225, 255) }; // of windows. also visible on the gray of the home menu
inline constexpr Color FocusColor = { IM_COL32(75, 133, 185, 255), IM_COL32(64, 130, 200, 255) }; // around the highlight, which is hard to see without it

struct StyleColor { ImGuiCol Id; Theme::Color Color; };
inline constexpr StyleColor Colors[] =
{
    { ImGuiCol_WindowBg, MenuColor },
    { ImGuiCol_PopupBg, MenuColor },
    { ImGuiCol_MenuBarBg, PanelColor },
    { ImGuiCol_TitleBg, MenuColor }, // so that the title doesn't look like a bar
    { ImGuiCol_TitleBgActive, MenuColor },
    { ImGuiCol_TitleBgCollapsed, MenuColor },
    { ImGuiCol_Border, EdgeColor },
    { ImGuiCol_Text, TextColor },
    { ImGuiCol_TextDisabled, DimColor },
    { ImGuiCol_TextLink, AccentColor },
    { ImGuiCol_Separator, LineColor },
    { ImGuiCol_NavCursor, FocusColor },
    { ImGuiCol_Button, ButtonColor },
    { ImGuiCol_ButtonHovered, HighlightColor },
    { ImGuiCol_ButtonActive, HeldColor },
    { ImGuiCol_FrameBg, FieldColor },
    { ImGuiCol_FrameBgHovered, HighlightColor },
    { ImGuiCol_FrameBgActive, HeldColor },
    { ImGuiCol_CheckMark, { MainTextColor, MainTextColor } },
    { ImGuiCol_CheckboxSelectedBg, MainColor },
    { ImGuiCol_SliderGrab, AccentColor },
    { ImGuiCol_SliderGrabActive, TextColor },
    { ImGuiCol_ScrollbarBg, {} },
    { ImGuiCol_ScrollbarGrab, DimColor },
    { ImGuiCol_ScrollbarGrabHovered, TextColor },
    { ImGuiCol_ScrollbarGrabActive, AccentColor },
    { ImGuiCol_Header, ChosenColor },
    { ImGuiCol_HeaderHovered, HighlightColor },
    { ImGuiCol_HeaderActive, HeldColor },
    { ImGuiCol_Tab, ButtonColor },
    { ImGuiCol_TabHovered, HeldColor },
    { ImGuiCol_TabSelected, HighlightColor },
    { ImGuiCol_TabSelectedOverline, AccentColor },
    { ImGuiCol_TabDimmed, PanelColor },
    { ImGuiCol_TabDimmedSelected, HighlightColor },
    { ImGuiCol_TabDimmedSelectedOverline, DimColor },
    { ImGuiCol_PlotHistogram, MainColor },
    { ImGuiCol_TableHeaderBg, {} }, // a gray bar looks like a control
    { ImGuiCol_TableBorderStrong, LineColor },
    { ImGuiCol_TableBorderLight, LineColor },
    { ImGuiCol_TableRowBg, {} },
    { ImGuiCol_TableRowBgAlt, PanelColor },
};

inline void PushStyle()
{
    ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 0.70f); // more than imgui's 0.6, because values are dim already
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 2 * GetPixelSize());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(WindowPadding, WindowPadding));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 10));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Gap, 8));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(Gap, 4)); // or highlights touch the label
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ControlRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, Detail::WindowRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, Detail::WindowRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, WindowPadding);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarPadding, (WindowPadding - 4) / 2); // only 4 are visible, but all of it can be touched
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, Detail::HandleSize);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 4.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_TabRounding, ControlRadius);
    for (const auto& entry : Colors)
        ImGui::PushStyleColor(entry.Id, entry.Color);
}

inline void PopStyle()
{
    ImGui::PopStyleColor(IM_COUNTOF(Colors));
    ImGui::PopStyleVar(15);
}
}

// only needed around ImGui::Begin(), BeginWindow() does it already
inline void Push()
{
    Detail::g_PushCount++;
    Detail::PushStyle();
}

inline void Pop()
{
    Detail::PopStyle();
    Detail::g_PushCount--;
}

inline void DrawStatusDot(ImVec2 center, ImU32 color)
{
    ImGui::GetWindowDrawList()->AddCircleFilled(center, 4, ImGui::GetColorU32(color));
}

inline void DrawChevron(ImVec2 center, bool highlighted)
{
    const ImVec2 points[] = { ImVec2(center.x - 3, center.y - 5), ImVec2(center.x + 2, center.y), ImVec2(center.x - 3, center.y + 5) };
    ImGui::GetWindowDrawList()->AddPolyline(points, IM_COUNTOF(points), ImGui::GetColorU32(highlighted ? AccentColor : DimColor), 2);
}

// two pixels thick, below pos
inline void DrawLine(ImVec2 pos, float width)
{
    ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + 2 * GetPixelSize()), LineColor);
}

// imgui's own is thinner, and moves everything below it by half a pixel
inline void Separator()
{
    DrawLine(ImGui::GetCursorScreenPos(), ImGui::GetContentRegionAvail().x);
    ImGui::Dummy(ImVec2(0, 0));
}
}
