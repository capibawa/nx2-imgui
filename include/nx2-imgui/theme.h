// all of the overlay's controls, see docs/theme.md
#pragma once
#include "theme/lists.h"
#include "theme/search.h"
#include "theme/settings.h"
#include "theme/table.h"

// ---- names from v0.10.0, so that older plugins still build. new code should use those in Theme

using Theme::RowHeight;
using Theme::ControlHeight;
using Theme::Gap;
static constexpr float SmallText = Theme::SmallTextSize, RowSpace = Theme::RowPadding;
// these stay dark, because older plugins draw white text
static constexpr ImU32 MainColor = Theme::MainColor.Dark;
static constexpr ImU32 MainHoveredColor = Theme::MainHoveredColor.Dark;
static constexpr ImU32 MainActiveColor = Theme::MainActiveColor.Dark;
static constexpr ImU32 ButtonColor = Theme::ButtonColor.Dark;
static constexpr ImU32 ButtonHoveredColor = Theme::HighlightColor.Dark;
static constexpr ImU32 ErrorColor = Theme::ErrorColor.Dark;
static constexpr ImU32 GoodColor = Theme::GoodColor.Dark;
static constexpr ImU32 BusyColor = Theme::BusyColor.Dark;
static constexpr ImU32 DimColor = Theme::DimColor.Dark;
static constexpr ImU32 LineColor = Theme::LineColor.Dark;
using Theme::GetPixelSize;
using Theme::BeginHud;
using Theme::AlignFirstText;
using Theme::Detail::HasButtonIcon;
using Theme::Detail::DrawButtonIcon;
using Theme::Detail::ButtonIcon;
static inline void SmallHint(const char* text) { Theme::SmallHint(text); }
using Theme::DrawLine;
using Theme::Separator;
static inline void DrawRowText(ImVec2 pos, float width, float start, float end, ImU32 color, const char* name, const char* text)
{
    Theme::DrawLine(pos, width);
    Theme::Detail::DrawRowText(pos, start, end, color, name, text);
}
using Theme::DragList;
using Theme::Detail::DragArea;
using Theme::WasDragged;
using Theme::KeepFocus;
static inline void DrawListTop(float) {} // lists fade out at the top now, without a line
using Theme::EndList;
using Theme::Detail::DrawHighlight;
using Theme::Detail::RowButton;
static inline void EndRow(ImVec2 start) { Theme::Detail::EndRow(start); }
using Theme::GetSizeText;

static inline void PushTheme() { Theme::Detail::PushStyle(); }
static inline void PopTheme() { Theme::Detail::PopStyle(); }
static inline bool BeginWindow(const char* title, ImGuiWindowFlags flags = 0)
{
    const bool is_shown = Theme::Detail::BeginWindow(title, nullptr, flags | ImGuiWindowFlags_AlwaysAutoResize);
    Theme::Detail::DrawWindowOutline(); // here, because older plugins call ImGui::End()
    return is_shown;
}

static inline bool IconButton(const char* label, float width, ImWchar icon, float height = ControlHeight)
{
    return Theme::Detail::Button(label, ImVec2(width, height), icon);
}

static inline bool MainButton(const char* label, ImVec2 size, ImWchar icon = 0) { return Theme::Detail::MainButton(label, size, icon); }
static inline bool BackButton(const char* label, float width) { return Theme::BackButton(label, ImVec2(width, ControlHeight)); }
static inline bool ThemeCheckbox(const char* label, bool* value) { return Theme::Checkbox(label, value); }

static inline void ThemeSlider(const char* name, float* value, float min, float max, const char* format)
{
    Theme::Slider(name, value, min, max, format);
}

template<typename F> static inline void ThemeCombo(const char* id, int* value, int count, F&& get_name)
{
    Theme::Choice(id, value, count, get_name);
}

// in v0.10.0, the scrollbar is part of the list's width
static inline float GetScrollbarSpace(float rows, float shown_rows) { return rows > shown_rows ? Theme::Detail::RowGap + ImGui::GetStyle().ScrollbarSize : 0; }

static inline void BeginList(const char* name, float width, int rows, float shown_rows, int hidden_rows = 0)
{
    const float space = GetScrollbarSpace(rows + hidden_rows, shown_rows);
    // makes the window as wide as the list
    float& right = ImGui::GetCurrentWindow()->DC.CursorMaxPos.x;
    right = ImMax(right, ImGui::GetCursorScreenPos().x + width);
    Theme::Detail::BeginList(name, width - (space > 0 ? ImGui::GetStyle().ScrollbarSize : 0), rows, shown_rows, hidden_rows, 0);
}

template<typename F> static inline bool DrawPage(float width, float button_width, ImU32 color, const char* title, const char* text, const char* button, F&& draw)
{
    return Theme::Detail::Page({ title, text, color }, width, button_width, button, draw);
}

// a row with the name on the left and space for its control on the right. true if the name was tapped
static inline bool BeginSetting(const char* name, float width, float control_width)
{
    const ImVec2 start = ImGui::GetCursorPos();
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    const bool tapped = ImGui::InvisibleButton(name, ImVec2(width - control_width, ControlHeight)) && !WasDragged();
    ImGui::PopItemFlag();
    ImGui::SetCursorPos(start);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(name);
    ImGui::SameLine(start.x + width - control_width);
    ImGui::SetNextItemWidth(control_width);
    return tapped;
}

// draws a line in the middle of the space below it
static inline void EndSetting(float width)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    DrawLine(ImVec2(pos.x, pos.y - ImGui::GetStyle().ItemSpacing.y / 2 - GetPixelSize()), width);
}
