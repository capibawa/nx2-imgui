#pragma once
#include "lists.h"
#include <type_traits>

namespace Theme
{
// the row or toolbar button owns the touch target
inline constexpr ImVec2 SwitchSize(48, 28);

inline void DrawSwitch(ImVec2 center, bool is_on)
{
    static constexpr float space = 4, radius = SwitchSize.y / 2;
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 pos(center.x - SwitchSize.x / 2, center.y - radius), end(pos.x + SwitchSize.x, pos.y + SwitchSize.y);
    list->AddRectFilled(pos, end, ImGui::GetColorU32(is_on ? MainHoveredColor : Detail::FieldColor), radius);
    if (!is_on)
        list->AddRect(pos, end, ImGui::GetColorU32(Detail::OutlineColor), radius, 2 * GetPixelSize());
    list->AddCircleFilled(ImVec2(is_on ? end.x - radius : pos.x + radius, center.y), radius - space, ImGui::GetColorU32(is_on ? IM_COL32_WHITE : DimColor));
}

// without a name, for a column of a table or list.
// Read the stored flag again after press, including integer flags and edits that failed.
template<typename T, typename F> inline bool TableSwitch(const char* id, float width, T& is_on, F&& press)
{
    const bool before = is_on;
    bool highlighted;
    if (FlatButton(id, ImVec2(width, ControlHeight), ImVec2(0, -2), &highlighted))
        press();
    DrawSwitch(ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter(), is_on);
    return before != bool(is_on);
}

namespace Detail
{
inline float SwitchWidth(const char* label) { return ImGui::CalcTextSize(label).x + Gap + SwitchSize.x; }
}

// a switch and its label share one target in a toolbar
template<typename T> inline bool Switch(const char* label, T* value)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float width = Detail::SwitchWidth(label);
    bool highlighted;
    const bool pressed = FlatButton(label, ImVec2(width, ControlHeight), ImVec2(-4, -2), &highlighted);
    if (pressed)
        *value = !*value;
    ImGui::GetWindowDrawList()->AddText(ImVec2(pos.x, pos.y + (ControlHeight - ImGui::GetFontSize()) / 2), ImGui::GetColorU32(ImGuiCol_Text), label);
    DrawSwitch(ImVec2(pos.x + width - SwitchSize.x / 2, pos.y + ControlHeight / 2), *value);
    return pressed;
}

// draw the accepted value, also when a setting couldn't be saved
template<typename T, typename F> inline bool SwitchWithHint(const char* name, const char* hint, float width, T& value, F&& press)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool before = value;
    ImGui::PushID(name);
    if (RowButton(ImVec2(width, RowHeight), true))
        press();
    ImGui::PopID();
    DrawRowText(pos, width, 0, width - SwitchSize.x - Gap, DimColor, name, hint);
    DrawSwitch(ImVec2(pos.x + width - SwitchSize.x / 2, pos.y + RowHeight / 2), value);
    return before != bool(value);
}

namespace Detail
{
// imgui handles touch, keyboard and gamepad input. the row highlight goes behind the track
template<typename T, typename F> inline bool SliderTrack(const char* id, T* value, T min, T max, F&& background)
{
    static constexpr float handle = 20, padding = 2;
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
    list->AddRectFilled(ImVec2(left + padding, y - 3), ImVec2(left + width - padding, y + 3), ImGui::GetColorU32(highlighted ? MenuColor : ButtonColor), 3);
    list->AddRectFilled(ImVec2(left + padding, y - 3), ImVec2(x, y + 3), ImGui::GetColorU32(AccentColor), 3);
    list->AddCircleFilled(ImVec2(x, y), handle / 2, ImGui::GetColorU32(IM_COL32_WHITE));
    return changed;
}

// keep the field as the last item for IsItemActive() and IsItemDeactivatedAfterEdit()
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
    char label[128];
    snprintf(label, sizeof(label), "###%s", name);
    const bool changed = SliderTrack(label, value, min, max, [](bool highlighted, bool held)
    {
        if (highlighted)
            DrawFocus(ImGui::GetWindowDrawList(), ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()), held);
    });
    char number[32];
    snprintf(number, sizeof(number), format, *value);
    snprintf(label, sizeof(label), "%s  %s", number, name);
    FieldLabel(label);
    return changed;
}

inline constexpr float ArrowWidth = 24;

inline void DrawArrow(float right, float y, bool highlighted)
{
    const ImVec2 points[] = { ImVec2(right - 10, y - 2), ImVec2(right - 5, y + 3), ImVec2(right, y - 2) };
    ImGui::GetWindowDrawList()->AddPolyline(points, IM_COUNTOF(points), ImGui::GetColorU32(highlighted ? AccentColor : DimColor), 2);
}

template<typename F> inline bool DrawChoices(ImGuiID popup, int* value, int count, F&& get_name, ImRect anchor, float row_width = 0)
{
    static constexpr float MinPopupWidth = 232, PopupPadding = 4, TextX = 14, CheckWidth = 40;
    if (!ImGui::IsPopupOpen(popup, 0))
    {
        ImGui::GetCurrentContext()->NextWindowData.ClearFlags(); // like BeginComboPopup()
        return false;
    }
    float width = (row_width ? MinPopupWidth : ImMax(MinPopupWidth, anchor.GetWidth())) - 2 * PopupPadding;
    for (int i = 0; i < count; i++)
        width = ImMax(width, TextX + ImGui::CalcTextSize(get_name(i)).x + CheckWidth);
    // open at the right of a row, or in line with the left edge of a field
    if (row_width)
    {
        width = ImMin(width, row_width);
        anchor.Min.x = anchor.Max.x - width - 2 * PopupPadding;
    }
    else
    {
        width = ImMin(width, ImGui::GetIO().DisplaySize.x - 2 * (ImGui::GetStyle().DisplaySafeAreaPadding.x + PopupPadding));
        anchor.Max.x = anchor.Min.x + width + 2 * PopupPadding;
        ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, 8 * ControlHeight + 2 * PopupPadding));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(PopupPadding, PopupPadding));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(PopupPadding, PopupPadding)); // a combo takes the space at its sides from this one
    const bool is_open = ImGui::BeginComboPopup(popup, anchor, ImGuiComboFlags_HeightLargest);
    ImGui::PopStyleVar(2);
    if (!is_open)
        return false;
    const int previous = *value;
    width = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 0);
    ImDrawList* list = ImGui::GetWindowDrawList();
    for (int i = 0; i < count; i++)
    {
        ImGui::PushID(i);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float y = pos.y + ControlHeight / 2, text_end = pos.x + width - CheckWidth;
        const char* text = get_name(i);
        bool highlighted;
        if (FlatButton("choice", ImVec2(width, ControlHeight), ImVec2(2, 2), &highlighted))
        {
            *value = i;
            ImGui::CloseCurrentPopup();
        }
        if (i == *value)
        {
            ImGui::SetItemDefaultFocus();
            ImGui::RenderCheckMark(list, ImVec2(pos.x + width - 30, y - 8), AccentColor, 16);
        }
        ImGui::PushStyleColor(ImGuiCol_Text, i == *value ? AccentColor : IM_COL32_WHITE);
        ImGui::RenderTextEllipsis(list, ImVec2(pos.x + TextX, y - ImGui::GetFontSize() / 2), ImVec2(text_end, pos.y + ControlHeight), text_end, text, text + strlen(text), nullptr);
        ImGui::PopStyleColor();
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    ImGui::EndCombo();
    return *value != previous;
}
}

// Standalone fields respect ImGui::SetNextItemWidth().
inline bool Slider(const char* name, int* value, int min, int max, const char* format)
{
    return Detail::StandaloneSlider(name, value, min, max, format);
}

inline bool Slider(const char* name, float* value, float min, float max, const char* format)
{
    return Detail::StandaloneSlider(name, value, min, max, format);
}

// a field in a toolbar or table uses the same choices as a full row
template<typename F> inline bool Choice(const char* id, int* value, int count, F&& get_name)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImRect box(pos.x, pos.y, pos.x + ImGui::CalcItemWidth(), pos.y + ImGui::GetFrameHeight());
    const ImGuiID item = ImGui::GetID(id), popup = ImHashStr("list", 0, item);
    bool highlighted;
    if (Detail::FlatButtonBehavior(item, box, 0, &highlighted))
        ImGui::OpenPopupEx(popup);
    const bool open = ImGui::IsPopupOpen(popup, 0);
    ImDrawList* list = ImGui::GetWindowDrawList();
    if (highlighted && !open)
        Detail::DrawFocus(list, box, ImGui::IsItemActive());
    else
        list->AddRectFilled(box.Min, box.Max, ImGui::GetColorU32(open ? HighlightColor : Detail::PanelColor), ControlRadius);
    const bool changed = Detail::DrawChoices(popup, value, count, get_name, box);
    const float y = box.GetCenter().y, right = box.Max.x - ImGui::GetStyle().FramePadding.x;
    Detail::DrawArrow(right, y, highlighted || open);
    const char* text = get_name(*value);
    ImGui::RenderTextEllipsis(list, ImVec2(box.Min.x + ImGui::GetStyle().FramePadding.x, y - ImGui::GetFontSize() / 2),
                              ImVec2(right - Detail::ArrowWidth, box.Max.y), right - Detail::ArrowWidth, text, text + strlen(text), nullptr);
    Detail::FieldLabel(id);
    return changed;
}

template<size_t N> inline bool Choice(const char* name, int* value, const char* const (&names)[N])
{
    return Choice(name, value, N, [&](int i) { return names[i]; });
}
}
