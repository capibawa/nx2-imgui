#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string>

namespace Theme
{
// even numbers are whole pixels at 1080p
inline constexpr float RowHeight = 60, ControlHeight = 40, Gap = 12, WindowPadding = 16;
inline constexpr float RowPadding = 10; // from what is in a row to the sides of its highlight
inline constexpr float ControlRadius = 6;
inline constexpr float SmallTextSize = 16;

namespace Detail
{
inline bool g_WantsLight;
inline int g_PushCount; // what is outside of a window with the theme stays dark, like huds
}

// one for each theme of the console. it's an ImU32 where one is needed, so read it while drawing and don't keep that
struct Color
{
    ImU32 Dark, Light;
    operator ImU32() const { return Detail::g_WantsLight && Detail::g_PushCount > 0 ? Light : Dark; }
};

// plugins do that by themselves, only apps need it. not between Push() and Pop()
inline void SetLight(bool light) { Detail::g_WantsLight = light; }

inline constexpr Color TextColor = { IM_COL32_WHITE, IM_COL32(28, 31, 36, 255) };
inline constexpr Color AccentColor = { IM_COL32(103, 186, 255, 255), IM_COL32(0, 93, 187, 255) };
inline constexpr Color EditedColor = { IM_COL32(210, 190, 255, 255), IM_COL32(87, 53, 159, 255) };
inline constexpr Color HighlightColor = { IM_COL32(32, 59, 86, 255), IM_COL32(214, 233, 252, 255) };
// text on these three is white in both
inline constexpr Color MainColor = { IM_COL32(40, 100, 180, 255), IM_COL32(24, 106, 201, 255) };
inline constexpr Color MainHoveredColor = { IM_COL32(52, 116, 200, 255), IM_COL32(14, 90, 180, 255) };
inline constexpr Color MainActiveColor = { IM_COL32(30, 85, 155, 255), IM_COL32(10, 74, 150, 255) };
inline constexpr Color ButtonColor = { IM_COL32(62, 66, 76, 255), IM_COL32(214, 220, 229, 255) };
inline constexpr Color ErrorColor = { IM_COL32(255, 130, 110, 255), IM_COL32(180, 34, 24, 255) };
inline constexpr Color GoodColor = { IM_COL32(110, 210, 130, 255), IM_COL32(15, 110, 48, 255) };
inline constexpr Color BusyColor = { IM_COL32(240, 190, 90, 255), IM_COL32(136, 80, 0, 255) };
inline constexpr Color DimColor = { IM_COL32(174, 183, 198, 255), IM_COL32(82, 90, 104, 255) };
inline constexpr Color LineColor = { IM_COL32(255, 255, 255, 25), IM_COL32(0, 0, 0, 23) };

inline float GetPixelSize() { return 1 / ImGui::GetIO().DisplayFramebufferScale.y; }

// not for plugins. what's in here can change with each version
namespace Detail
{
inline constexpr float MenuTextSize = 18, TitleTextSize = 24, WindowRadius = 10;
inline constexpr float LetterOffset = 1; // letters are a bit below the middle of their line. for a mark next to one
inline constexpr float HandleSize = 20; // of a slider, and the shortest one of a scrollbar
inline constexpr Color MenuColor = { IM_COL32(16, 18, 22, 255), IM_COL32(252, 252, 253, 255) };
inline constexpr Color PanelColor = { IM_COL32(27, 30, 36, 255), IM_COL32(236, 239, 243, 255) };
inline constexpr Color FieldColor = { IM_COL32(38, 42, 50, 255), IM_COL32(226, 231, 238, 255) };
inline constexpr Color SwitchOffColor = { IM_COL32(8, 10, 13, 255), IM_COL32(240, 242, 245, 255) };
inline constexpr Color HeldColor = { IM_COL32(19, 47, 76, 255), IM_COL32(196, 222, 250, 255) }; // of what isn't a blue button
inline constexpr Color ChosenColor = { MainColor.Dark, IM_COL32(178, 211, 245, 255) }; // a line in a list
inline constexpr Color ChosenHoveredColor = { MainHoveredColor.Dark, IM_COL32(155, 197, 240, 255) };
inline constexpr ImU32 MainTextColor = IM_COL32_WHITE, MainIconColor = IM_COL32(225, 235, 250, 255); // on blue
inline constexpr Color OutlineColor = { IM_COL32(120, 124, 132, 255), IM_COL32(128, 132, 140, 255) }; // clear on the gray of the home menu too

struct StyleColor { ImGuiCol Id; Theme::Color Color; };
inline constexpr StyleColor Colors[] =
{
    { ImGuiCol_WindowBg, MenuColor },
    { ImGuiCol_PopupBg, MenuColor },
    { ImGuiCol_MenuBarBg, PanelColor },
    { ImGuiCol_TitleBg, PanelColor },
    { ImGuiCol_TitleBgActive, PanelColor },
    { ImGuiCol_TitleBgCollapsed, PanelColor },
    { ImGuiCol_Border, OutlineColor },
    { ImGuiCol_Text, TextColor },
    { ImGuiCol_TextDisabled, DimColor },
    { ImGuiCol_TextLink, AccentColor },
    { ImGuiCol_Separator, LineColor },
    { ImGuiCol_NavCursor, AccentColor },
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
    { ImGuiCol_TableBorderStrong, OutlineColor },
    { ImGuiCol_TableBorderLight, LineColor },
    { ImGuiCol_TableRowBg, {} },
    { ImGuiCol_TableRowBgAlt, PanelColor },
};

inline void PushStyle()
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
    for (const auto& entry : Colors)
        ImGui::PushStyleColor(entry.Id, entry.Color);
}

inline void PopStyle()
{
    ImGui::PopStyleColor(IM_COUNTOF(Colors));
    ImGui::PopStyleVar(13);
}
}

// BeginWindow() does this too. only needed around ImGui::Begin()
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
