#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>

namespace Theme
{
// Even coordinates stay on whole pixels at 1080p.
inline constexpr float RowHeight = 60, ControlHeight = 40, Gap = 12;
inline constexpr float SmallText = 16, ControlRadius = 6;
inline constexpr float RowSpace = 6; // from what is in a row to its highlight

inline constexpr ImU32 AccentColor = IM_COL32(103, 186, 255, 255);
inline constexpr ImU32 HighlightColor = IM_COL32(32, 59, 86, 255);
inline constexpr ImU32 MainColor = IM_COL32(40, 100, 180, 255);
inline constexpr ImU32 MainHoveredColor = IM_COL32(55, 120, 205, 255);
inline constexpr ImU32 MainActiveColor = IM_COL32(30, 85, 155, 255);
inline constexpr ImU32 ButtonColor = IM_COL32(62, 66, 76, 255);
inline constexpr ImU32 ButtonHoveredColor = HighlightColor;
inline constexpr ImU32 ErrorColor = IM_COL32(255, 130, 110, 255);
inline constexpr ImU32 GoodColor = IM_COL32(110, 210, 130, 255);
inline constexpr ImU32 BusyColor = IM_COL32(240, 190, 90, 255);
inline constexpr ImU32 DimColor = IM_COL32(174, 183, 198, 255);
inline constexpr ImU32 LineColor = IM_COL32(255, 255, 255, 25);

inline float GetPixelSize() { return 1 / ImGui::GetIO().DisplayFramebufferScale.y; }

// only for the overlay itself. what's in here can change with each version
namespace Detail
{
inline constexpr float MenuText = 18, TitleText = 24, WindowRadius = 10;
inline constexpr ImU32 MenuColor = IM_COL32(32, 35, 41, 255);
inline constexpr ImU32 PanelColor = IM_COL32(43, 47, 54, 255);
inline constexpr ImU32 FieldColor = IM_COL32(22, 25, 30, 255);
inline constexpr ImU32 OutlineColor = IM_COL32(255, 255, 255, 70);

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
    { ImGuiCol_ButtonHovered, ButtonHoveredColor },
    { ImGuiCol_ButtonActive, MainActiveColor },
    { ImGuiCol_FrameBg, PanelColor },
    { ImGuiCol_FrameBgHovered, HighlightColor },
    { ImGuiCol_FrameBgActive, MainActiveColor },
    { ImGuiCol_CheckMark, IM_COL32_WHITE },
    { ImGuiCol_CheckboxSelectedBg, MainColor },
    { ImGuiCol_SliderGrab, AccentColor },
    { ImGuiCol_SliderGrabActive, IM_COL32_WHITE },
    { ImGuiCol_Header, MainColor },
    { ImGuiCol_HeaderHovered, HighlightColor },
    { ImGuiCol_HeaderActive, MainActiveColor },
    { ImGuiCol_PlotHistogram, MainColor },
    { ImGuiCol_TableHeaderBg, 0 }, // a gray bar looks like a control
};
}

inline void Push()
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, GetPixelSize());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 16));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 10));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Gap, 8));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(Gap, 4)); // or a highlight touches the label next to it
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ControlRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, Detail::WindowRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, Detail::WindowRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 12.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 4.0f);
    for (const auto& entry : Detail::Colors)
        ImGui::PushStyleColor(entry.Id, entry.Color);
}

inline void Pop()
{
    ImGui::PopStyleColor(IM_COUNTOF(Detail::Colors));
    ImGui::PopStyleVar(11);
}

// the title starts where the content does
inline bool BeginFixedWindow(const char* title, bool* open, ImGuiWindowFlags flags = 0)
{
    ImGui::PushFont(nullptr, Detail::TitleText);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().WindowPadding.x, (ControlHeight - Detail::TitleText) / 2));
    const bool is_shown = ImGui::Begin(title, open, flags | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
    ImGui::PopStyleVar();
    ImGui::PopFont();
    return is_shown;
}

// as large as what is in it
inline bool BeginWindow(const char* title, ImGuiWindowFlags flags = 0)
{
    return BeginFixedWindow(title, nullptr, flags | ImGuiWindowFlags_AlwaysAutoResize);
}

// for what stays on screen during a game. in a corner of the screen, 0 is left or top, and 1 is right or bottom.
// it's only drawn, and stays behind the menu
inline void BeginHud(const char* name, float x, float y)
{
    static constexpr float space = 16;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(ImLerp(space, screen.x - space, x), ImLerp(space, screen.y - space, y)), 0, ImVec2(x, y));
    ImGui::SetNextWindowBgAlpha(0.6f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, GetPixelSize());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::Begin(name, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing |
                                ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleVar(2);
}

// letters start a bit below the top of their line. without this, the space above them looks larger than the one at the bottom
inline void AlignFirstText() { ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 4); }

// the console's fonts have the buttons of the controller, like 0xE0E0 for a. false if there's only imgui's font
inline bool HasButtonIcon(ImWchar icon) { return icon != 0 && ImGui::GetFont()->IsGlyphInFont(icon); }

// 0 for a key without one
inline ImWchar GetButtonIcon(ImGuiKey key)
{
    switch (key)
    {
    case ImGuiKey_GamepadFaceRight: return 0xE0E0; // a
    case ImGuiKey_GamepadFaceDown:  return 0xE0E1; // b
    case ImGuiKey_GamepadFaceUp:    return 0xE0E2; // x
    case ImGuiKey_GamepadFaceLeft:  return 0xE0E3; // y
    case ImGuiKey_GamepadL1:        return 0xE0E4;
    case ImGuiKey_GamepadR1:        return 0xE0E5;
    case ImGuiKey_GamepadL2:        return 0xE0E6;
    case ImGuiKey_GamepadR2:        return 0xE0E7;
    case ImGuiKey_GamepadDpadUp:    return 0xE0EB;
    case ImGuiKey_GamepadDpadDown:  return 0xE0EC;
    case ImGuiKey_GamepadDpadLeft:  return 0xE0ED;
    case ImGuiKey_GamepadDpadRight: return 0xE0EE;
    case ImGuiKey_GamepadStart:     return 0xE0EF; // plus
    case ImGuiKey_GamepadBack:      return 0xE0F0; // minus
    default:                        return 0;
    }
}

inline void DrawButtonIcon(ImDrawList* list, ImVec2 center, ImWchar icon, ImU32 color)
{
    // not as text, those fonts have another baseline than imgui's
    const ImFontGlyph* glyph = ImGui::GetFontBaked()->FindGlyph(icon);
    const float pixel = GetPixelSize(), width = glyph->X1 - glyph->X0, height = glyph->Y1 - glyph->Y0;
    const ImVec2 pos(ImFloor((center.x - width / 2) / pixel) * pixel, ImFloor((center.y - height / 2) / pixel) * pixel);
    list->AddImage(ImGui::GetIO().Fonts->TexRef, pos, ImVec2(pos.x + width, pos.y + height), ImVec2(glyph->U0, glyph->V0), ImVec2(glyph->U1, glyph->V1), color);
}

// an icon in a line of dim text. shows the name if there's only imgui's font
inline void ButtonIcon(ImWchar icon, const char* name)
{
    if (!HasButtonIcon(icon))
        return ImGui::TextDisabled("%s", name);
    const float size = ImGui::GetFontSize();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImVec2 pos(window->DC.CursorPos.x, window->DC.CursorPos.y + window->DC.CurrLineTextBaseOffset); // next to a button, text is lower
    DrawButtonIcon(window->DrawList, ImVec2(pos.x + size / 2, pos.y + size / 2 + 2), icon, DimColor); // letters are a bit below the middle
    ImGui::ItemSize(ImVec2(size, size), 0);
    ImGui::ItemAdd(ImRect(pos, ImVec2(pos.x + size, pos.y + size)), 0);
}

namespace Detail
{
inline bool IconButton(const char* label, float width, ImWchar icon, float height, ImU32 icon_color)
{
    static constexpr float space = 6;
    if (!HasButtonIcon(icon))
        return ImGui::Button(label, ImVec2(width, height));
    const float text_width = ImGui::CalcTextSize(label).x, icon_width = ImGui::GetFontSize() + space;
    // the text moves to the right, so that both together are in the middle
    ImGui::PushStyleVarX(ImGuiStyleVar_ButtonTextAlign, 0.5f + icon_width / 2 / (width - 2 * ImGui::GetStyle().FramePadding.x - text_width));
    const bool pressed = ImGui::Button(label, ImVec2(width, height));
    ImGui::PopStyleVar();
    const ImVec2 center = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter();
    DrawButtonIcon(ImGui::GetWindowDrawList(), ImVec2(center.x - (text_width + space) / 2, center.y + 2), icon, ImGui::GetColorU32(icon_color)); // letters are a bit below the middle
    return pressed;
}
}

// shows the button of the controller that does the same. ShortcutButton() also makes it do that
inline bool IconButton(const char* label, float width, ImWchar icon, float height = ControlHeight)
{
    return Detail::IconButton(label, width, icon, height, DimColor);
}

// for what one most likely wants to do. with an icon like IconButton() if there's one
inline bool MainButton(const char* label, ImVec2 size, ImWchar icon = 0)
{
    static constexpr ImU32 icon_color = IM_COL32(225, 235, 250, 255); // the usual one is hard to see on blue
    ImGui::PushStyleColor(ImGuiCol_Button, MainColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, MainHoveredColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, MainActiveColor);
    const bool pressed = icon != 0 ? Detail::IconButton(label, size.x, icon, size.y, icon_color) : ImGui::Button(label, size);
    ImGui::PopStyleColor(3);
    return pressed;
}

// the key presses it too, and it shows the icon of that key. flags like ImGuiInputFlags_Repeat
inline bool ShortcutButton(const char* label, float width, ImGuiKey key, ImGuiInputFlags flags = 0, float height = ControlHeight)
{
    ImGui::SetNextItemShortcut(key, flags);
    return IconButton(label, width, GetButtonIcon(key), height);
}

inline bool MainShortcutButton(const char* label, float width, ImGuiKey key, ImGuiInputFlags flags = 0, float height = ControlHeight)
{
    ImGui::SetNextItemShortcut(key, flags);
    return MainButton(label, ImVec2(width, height), GetButtonIcon(key));
}

// imgui's own looks as if it was off while it has the highlight
inline bool Checkbox(const char* label, bool* value)
{
    const int colors = *value ? 2 : 0;
    if (*value)
    {
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, MainHoveredColor);
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, MainActiveColor);
    }
    // without a border, an empty one is hard to see
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, *value ? 0 : 2 * GetPixelSize());
    const bool pressed = ImGui::Checkbox(label, value);
    ImGui::PopStyleColor(colors);
    ImGui::PopStyleVar();
    return pressed;
}

namespace Detail
{
inline constexpr StyleColor DangerColors[] =
{
    { ImGuiCol_Button, IM_COL32(92, 40, 40, 255) },
    { ImGuiCol_ButtonHovered, IM_COL32(150, 52, 48, 255) },
    { ImGuiCol_ButtonActive, IM_COL32(120, 40, 38, 255) },
    { ImGuiCol_Text, IM_COL32(255, 200, 190, 255) },
};
}

// for what can lose something
inline bool DangerButton(const char* label, ImVec2 size)
{
    for (const auto& entry : Detail::DangerColors)
        ImGui::PushStyleColor(entry.Id, entry.Color);
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(IM_COUNTOF(Detail::DangerColors));
    return pressed;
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

inline void SmallHint(const char* text)
{
    ImGui::PushFont(nullptr, SmallText);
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
