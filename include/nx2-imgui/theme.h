// Include this header for all of the overlay's controls. See docs/theme.md.
#pragma once
#include "theme/settings.h"

// Names used by plugins and apps built against v0.10.0.
using Theme::RowHeight;
using Theme::ControlHeight;
using Theme::Gap;
using Theme::SmallText;
using Theme::RowSpace;
using Theme::MainColor;
using Theme::MainHoveredColor;
using Theme::MainActiveColor;
using Theme::ButtonColor;
using Theme::ButtonHoveredColor;
using Theme::ErrorColor;
using Theme::GoodColor;
using Theme::BusyColor;
using Theme::DimColor;
using Theme::LineColor;
using Theme::GetPixelSize;
using Theme::BeginWindow;
using Theme::BeginHud;
using Theme::AlignFirstText;
using Theme::HasButtonIcon;
using Theme::DrawButtonIcon;
using Theme::ButtonIcon;
using Theme::IconButton;
using Theme::MainButton;
using Theme::SmallHint;
using Theme::DrawLine;
using Theme::Separator;
using Theme::DrawRowText;
using Theme::DragList;
using Theme::DragArea;
using Theme::WasDragged;
using Theme::KeepFocus;
using Theme::GetScrollbarSpace;
using Theme::DrawListTop;
using Theme::BeginList;
using Theme::EndList;
using Theme::DrawHighlight;
using Theme::RowButton;
using Theme::EndRow;
using Theme::BackButton;
using Theme::DrawPage;
using Theme::GetSizeText;

static inline void PushTheme() { Theme::Push(); }
static inline void PopTheme() { Theme::Pop(); }
static inline bool ThemeCheckbox(const char* label, bool* value) { return Theme::Checkbox(label, value); }

static inline void ThemeSlider(const char* name, float* value, float min, float max, const char* format)
{
    Theme::Slider(name, value, min, max, format);
}

template<typename F> static inline void ThemeCombo(const char* id, int* value, int count, F&& get_name)
{
    Theme::Choice(id, value, count, get_name);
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
