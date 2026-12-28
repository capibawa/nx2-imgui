#pragma once
#include "buttons.h"
#include <type_traits>

namespace Theme
{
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

inline constexpr ImVec2 SwitchSize(48, 28);

inline void DrawSwitch(ImVec2 center, bool is_on)
{
    static constexpr float space = 4, radius = SwitchSize.y / 2;
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 pos(center.x - SwitchSize.x / 2, center.y - radius), end(pos.x + SwitchSize.x, pos.y + SwitchSize.y);
    list->AddRectFilled(pos, end, ImGui::GetColorU32(is_on ? MainHoveredColor : Detail::SwitchOffColor), radius);
    if (!is_on)
        list->AddRect(pos, end, ImGui::GetColorU32(Detail::OutlineColor), radius, 2 * GetPixelSize());
    list->AddCircleFilled(ImVec2(is_on ? end.x - radius : pos.x + radius, center.y), radius - space, ImGui::GetColorU32(is_on ? Detail::MainTextColor : DimColor));
}

namespace Detail
{
inline float GetSwitchWidth(const char* label)
{
    const float text = ImGui::CalcTextSize(label, nullptr, true).x;
    return SwitchSize.x + (text > 0 ? text + Gap : 0);
}

inline bool PressSwitch(const char* label, float width)
{
    // in a column, the highlight is as wide as that is
    return FlatButton(label, ImVec2(width > 0 ? width : GetSwitchWidth(label), ControlHeight), ImVec2(width > 0 ? 0 : -8, -2));
}

inline void DrawPressedSwitch(const char* label, bool is_on)
{
    const ImRect box(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    const float width = ImMin(GetSwitchWidth(label), box.GetWidth()), x = box.GetCenter().x - width / 2, y = box.GetCenter().y;
    DrawText(ImVec2(x, y - ImGui::GetFontSize() / 2), width - SwitchSize.x - Gap, label, ImGui::FindRenderedTextEnd(label));
    DrawSwitch(ImVec2(x + width - SwitchSize.x / 2, y), is_on);
}
}

// for a toolbar or a column of a list. with a width it's in the middle of that, and all of it can be touched
template<typename T> inline bool Switch(const char* label, T* value, float width = 0)
{
    const bool pressed = Detail::PressSwitch(label, width);
    if (pressed)
        *value = !*value;
    Detail::DrawPressedSwitch(label, *value);
    return pressed;
}

// doesn't change it itself, for what can fail or is a flag. true if it was pressed
inline bool Switch(const char* label, bool is_on, float width = 0)
{
    const bool pressed = Detail::PressSwitch(label, width);
    Detail::DrawPressedSwitch(label, is_on);
    return pressed;
}

namespace Detail
{
// imgui handles touch, keyboard and gamepad input. the row highlight goes behind the track
template<typename T, typename F> inline bool SliderTrack(const char* id, T* value, T min, T max, F&& background)
{
    static constexpr float handle = HandleSize, padding = 2;
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, handle);
    static constexpr ImGuiCol colors[] = { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_NavCursor };
    for (const ImGuiCol color : colors)
        ImGui::PushStyleColor(color, 0);
    static constexpr bool integer = std::is_same_v<T, int>;
    const bool changed = ImGui::SliderScalar(id, integer ? ImGuiDataType_S32 : ImGuiDataType_Float, value, &min, &max, "", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
    ImGui::PopStyleColor(IM_COUNTOF(colors));
    ImGui::PopStyleVar();
    const bool held = ImGui::IsItemActive(), highlighted = held || ImGui::IsItemHovered();
    background(highlighted, held);
    const ImRect box(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    const float left = box.Min.x, y = box.GetCenter().y, width = box.GetWidth();

    // imgui makes its handle wider if there are only a few steps
    const float grab = integer && max > min ? ImMax((width - 2 * padding) / (max - min + 1), handle) : handle;
    const float space = ImMin(width / 2, padding + grab / 2);
    const float fraction = max == min ? 0 : ImSaturate((float)(*value - min) / (max - min));
    const float x = ImLerp(left + space, left + width - space, fraction);
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(ImVec2(left + padding, y - 3), ImVec2(left + width - padding, y + 3), ImGui::GetColorU32(OutlineColor), 3);
    list->AddRectFilled(ImVec2(left + padding, y - 3), ImVec2(x, y + 3), ImGui::GetColorU32(AccentColor), 3);
    list->AddCircleFilled(ImVec2(x, y), handle / 2, ImGui::GetColorU32(TextColor));
    return changed;
}

// the field stays the last item, for functions like ImGui::IsItemDeactivatedAfterEdit()
inline void FieldLabel(const char* text)
{
    const char* end = ImGui::FindRenderedTextEnd(text);
    if (end == text)
        return;
    ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float padding = ImGui::GetStyle().FramePadding.y;
    ImGui::ItemSize(ImGui::CalcTextSize(text, end), padding);
    ImGui::RenderText(ImVec2(pos.x, pos.y + padding), text, end);
}

template<typename T> inline bool StandaloneSlider(const char* name, T* value, T min, T max, const char* format)
{
    ImGui::PushID(name);
    const bool changed = SliderTrack("##slider", value, min, max, [](bool highlighted, bool held)
    {
        if (highlighted)
        {
            ImRect box(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            box.Expand(ImVec2(4, 0)); // leave room for the handle at either end
            DrawFocus(ImGui::GetWindowDrawList(), box, held);
        }
    });
    ImGui::PopID();
    char number[32];
    snprintf(number, sizeof(number), format, *value);
    FieldLabel(number);
    FieldLabel(name);
    return changed;
}

inline constexpr float ArrowWidth = 24;
inline constexpr float PopupPadding = 6, ChoicePadding = 8;
inline constexpr float FieldPadding = PopupPadding + ChoicePadding; // align the field with its entries

// callbacks can return a string or a literal
inline const char* AsText(const std::string& text) { return text.c_str(); }
inline const char* AsText(const char* text) { return text; }

inline void DrawArrow(float right, float y, bool highlighted)
{
    const ImVec2 points[] = { ImVec2(right - 10, y - 2), ImVec2(right - 5, y + 3), ImVec2(right, y - 2) };
    ImGui::GetWindowDrawList()->AddPolyline(points, IM_COUNTOF(points), ImGui::GetColorU32(highlighted ? AccentColor : DimColor), 2);
}

template<typename F> inline bool DrawChoices(ImGuiID popup, int* value, int count, F&& get_name, ImRect anchor, float row_width = 0)
{
    static constexpr float MinPopupWidth = 232, CheckSize = 16, CheckWidth = ChoicePadding + CheckSize + Gap;
    static constexpr int ShownChoices = 8;
    if (!ImGui::IsPopupOpen(popup, 0))
    {
        ImGui::GetCurrentContext()->NextWindowData.ClearFlags(); // like BeginComboPopup()
        return false;
    }
    // that of a row shows all of them
    const float sides = 2 * PopupPadding + (row_width || count <= ShownChoices ? 0 : ImGui::GetStyle().ScrollbarSize);
    float width = (row_width ? MinPopupWidth : ImMax(MinPopupWidth, anchor.GetWidth())) - sides;
    for (int i = 0; i < count; i++)
        width = ImMax(width, ChoicePadding + ImGui::CalcTextSize(AsText(get_name(i))).x + CheckWidth);
    // open at the right of a row, or in line with the left edge of a field
    if (row_width)
    {
        width = ImMin(width, row_width);
        anchor.Min.x = anchor.Max.x - width - sides;
    }
    else
    {
        width = ImMin(width, ImGui::GetIO().DisplaySize.x - 2 * ImGui::GetStyle().DisplaySafeAreaPadding.x - sides);
        anchor.Max.x = anchor.Min.x + width + sides;
        ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, ShownChoices * ControlHeight + 2 * PopupPadding));
    }
    anchor.Expand(ImVec2(0, 4)); // keep the popup clear of the field above or below it
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(PopupPadding, PopupPadding));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(PopupPadding, PopupPadding)); // a combo takes the space at its sides from this one
    const bool is_open = ImGui::BeginComboPopup(popup, anchor, ImGuiComboFlags_HeightLargest);
    ImGui::PopStyleVar(2);
    if (!is_open)
        return false;
    const int previous = *value;
    width = ImMin(width, ImGui::GetContentRegionAvail().x); // in its first picture, it doesn't have the scrollbar yet
    ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 0);
    ImDrawList* list = ImGui::GetWindowDrawList();
    for (int i = 0; i < count; i++)
    {
        ImGui::PushID(i);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float y = pos.y + ControlHeight / 2, text_end = pos.x + width - CheckWidth;
        if (FlatButton("choice", ImVec2(width, ControlHeight)))
        {
            *value = i;
            ImGui::CloseCurrentPopup();
        }
        if (i == *value)
        {
            ImGui::SetItemDefaultFocus();
            ImGui::RenderCheckMark(list, ImVec2(pos.x + width - ChoicePadding - CheckSize, y - CheckSize / 2), AccentColor, CheckSize);
        }
        const ImVec2 start(pos.x + ChoicePadding, y - ImGui::GetFontSize() / 2);
        Theme::DrawText(start, text_end - start.x, AsText(get_name(i)), i == *value ? AccentColor : TextColor);
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    ImGui::EndCombo();
    return *value != previous;
}
}

// ---- without a row. their width is that of ImGui::SetNextItemWidth(), and the name is at their right side

inline bool Slider(const char* name, int* value, int min, int max, const char* format = "%d")
{
    return Detail::StandaloneSlider(name, value, min, max, format);
}

inline bool Slider(const char* name, float* value, float min, float max, const char* format = "%.3f")
{
    return Detail::StandaloneSlider(name, value, min, max, format);
}

// one of several. get_name returns that of an index, as a const char* or std::string
template<typename F> inline bool Choice(const char* name, int* value, int count, F&& get_name)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImRect box(pos.x, pos.y, pos.x + ImGui::CalcItemWidth(), pos.y + ImGui::GetFrameHeight());
    const ImGuiID item = ImGui::GetID(name), popup = ImHashStr("list", 0, item);
    bool highlighted;
    if (Detail::FlatButtonBehavior(item, box, 0, &highlighted))
        ImGui::OpenPopupEx(popup);
    const bool open = ImGui::IsPopupOpen(popup, 0);
    ImDrawList* list = ImGui::GetWindowDrawList();
    if (highlighted && !open)
        Detail::DrawFocus(list, box, ImGui::IsItemActive());
    else
        list->AddRectFilled(box.Min, box.Max, ImGui::GetColorU32(open ? HighlightColor : Detail::FieldColor), ControlRadius);
    const bool changed = Detail::DrawChoices(popup, value, count, get_name, box);
    const float y = box.GetCenter().y, right = box.Max.x - Detail::FieldPadding;
    Detail::DrawArrow(right, y, highlighted || open);
    const ImVec2 start(box.Min.x + Detail::FieldPadding, y - ImGui::GetFontSize() / 2);
    Detail::DrawText(start, right - Detail::ArrowWidth - start.x, Detail::AsText(get_name(*value)));
    Detail::FieldLabel(name);
    return changed;
}

template<size_t N> inline bool Choice(const char* name, int* value, const char* const (&names)[N])
{
    return Choice(name, value, N, [&](int i) { return names[i]; });
}

// where a progress has its text
enum ProgressText
{
    ProgressText_Inside, // in the middle of the bar
    ProgressText_Right,  // next to it
};

namespace Detail
{
// the bar is filled from start to end, both are from 0 to 1
inline void ProgressBar(float start, float end, float width, const char* text, ProgressText place, const char* longest_text)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos(), size = ImGui::CalcTextSize(text);
    if (width <= 0)
        width = ImGui::GetContentRegionAvail().x;
    // a long label can use up to half the space beside the bar
    const float available = ImMax(0.0f, ImFloor((width - Gap) / 2));
    const float text_width = place == ProgressText_Right ? ImMin(available, ImMax(size.x, ImGui::CalcTextSize(longest_text).x)) : 0;
    const float bar_width = width - (text_width > 0 ? text_width + Gap : 0);
    const ImRect bar(pos, ImVec2(pos.x + bar_width, pos.y + ControlHeight));
    ImGui::ItemSize(bar.GetSize(), ImGui::GetStyle().FramePadding.y);
    if (ImGui::ItemAdd(bar, 0))
    {
        ImDrawList* list = ImGui::GetWindowDrawList();
        const float left = pos.x + start * bar_width, right = pos.x + end * bar_width;
        const float inset = ImMax(Gap / 2, ImFloor((bar_width - size.x) / 2));
        const ImVec2 text_pos(pos.x + inset, pos.y + ImFloor((ControlHeight - size.y) / 2));
        const bool has_text = text_width == 0 && *text != 0;
        list->AddRectFilled(bar.Min, bar.Max, ImGui::GetColorU32(FieldColor), ControlRadius);
        if (has_text)
            Theme::DrawText(text_pos, bar_width - 2 * inset, text);
        if (left < right)
        {
            ImGui::RenderRectFilledInRangeH(list, bar, ImGui::GetColorU32(MainColor), left, right, ControlRadius);
            // the same letters again, dark ones can't be read on blue
            if (has_text)
            {
                ImGui::PushClipRect(ImVec2(left, bar.Min.y), ImVec2(right, bar.Max.y), true);
                Theme::DrawText(text_pos, bar_width - 2 * inset, text, MainTextColor);
                ImGui::PopClipRect();
            }
        }
    }
    if (text_width == 0)
        return;
    ImGui::SameLine(0, Gap);
    if (size.x <= text_width)
        return TextRight(text, text_width);
    Theme::DrawText(ImVec2(bar.Max.x + Gap, pos.y + (ControlHeight - size.y) / 2), text_width, text);
    ImGui::Dummy(ImVec2(text_width, ControlHeight));
}
}

// how much is done, from 0 to 1. a width of 0 is up to the side of the window.
// next to a text at its right side, the bar gets shorter when that gets longer. longest_text keeps it as it is
inline void Progress(float part, float width, const char* text = "", ProgressText place = ProgressText_Inside, const char* longest_text = "")
{
    Detail::ProgressBar(0, ImSaturate(part), width, text, place, longest_text);
}

// for when that isn't known. a part of the bar moves back and forth
inline void IndeterminateProgress(float width, const char* text = "", ProgressText place = ProgressText_Inside, const char* longest_text = "")
{
    static constexpr float block = 0.2f, seconds = 1.2f; // from one side to the other. it's slower near them
    const float start = (1 - block) * (1 - ImCos((float)fmod(ImGui::GetTime() / seconds, 2) * IM_PI)) / 2;
    Detail::ProgressBar(start, start + block, width, text, place, longest_text);
}
}
