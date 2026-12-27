// how the overlay, our plugins and most examples look, and what fingers need.
// positions and sizes have to be even, so that they are whole pixels at 1080p
#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>

static constexpr float RowHeight = 60, ControlHeight = 40, ListButtonHeight = 44, Gap = 12, SmallText = 16;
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
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(Gap, 4)); // or a highlight touches the label next to it
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 12.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 4.0f);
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
    ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, 0); // a gray bar looks like a control
}

static inline void PopTheme()
{
    ImGui::PopStyleColor(15);
    ImGui::PopStyleVar(11);
}

// the title starts where the content does
static inline bool BeginFixedWindow(const char* title, bool* open, ImGuiWindowFlags flags = 0)
{
    ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, ImGui::GetStyle().WindowPadding.x);
    const bool is_shown = ImGui::Begin(title, open, flags | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
    ImGui::PopStyleVar();
    return is_shown;
}

// as large as what is in it
static inline bool BeginWindow(const char* title, ImGuiWindowFlags flags = 0)
{
    return BeginFixedWindow(title, nullptr, flags | ImGuiWindowFlags_AlwaysAutoResize);
}

// for what stays on screen during a game. in a corner of the screen, 0 is left or top, and 1 is right or bottom.
// it's only drawn, and stays behind the menu
static inline void BeginHud(const char* name, float x, float y)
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
static inline void AlignFirstText() { ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 4); }

// the console's fonts have the buttons of the controller, like 0xE0E0 for a. false if there's only imgui's font
static inline bool HasButtonIcon(ImWchar icon) { return ImGui::GetFont()->IsGlyphInFont(icon); }

static inline void DrawButtonIcon(ImDrawList* list, ImVec2 center, ImWchar icon, ImU32 color)
{
    // not as text, those fonts have another baseline than imgui's
    const ImFontGlyph* glyph = ImGui::GetFontBaked()->FindGlyph(icon);
    const float pixel = GetPixelSize(), width = glyph->X1 - glyph->X0, height = glyph->Y1 - glyph->Y0;
    const ImVec2 pos(ImFloor((center.x - width / 2) / pixel) * pixel, ImFloor((center.y - height / 2) / pixel) * pixel);
    list->AddImage(ImGui::GetIO().Fonts->TexRef, pos, ImVec2(pos.x + width, pos.y + height), ImVec2(glyph->U0, glyph->V0), ImVec2(glyph->U1, glyph->V1), color);
}

// an icon in a line of dim text. shows the name if there's only imgui's font
static inline void ButtonIcon(ImWchar icon, const char* name)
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

// shows the button of the controller that does the same
static inline bool IconButton(const char* label, float width, ImWchar icon, float height = ControlHeight)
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
    DrawButtonIcon(ImGui::GetWindowDrawList(), ImVec2(center.x - (text_width + space) / 2, center.y + 2), icon, ImGui::GetColorU32(DimColor)); // letters are a bit below the middle
    return pressed;
}

// for what one most likely wants to do. with an icon like IconButton() if there's one
static inline bool MainButton(const char* label, ImVec2 size, ImWchar icon = 0)
{
    ImGui::PushStyleColor(ImGuiCol_Button, MainColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, MainHoveredColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, MainActiveColor);
    const bool pressed = icon != 0 ? IconButton(label, size.x, icon, size.y) : ImGui::Button(label, size);
    ImGui::PopStyleColor(3);
    return pressed;
}

// imgui's own looks as if it was off while it has the highlight
static inline bool ThemeCheckbox(const char* label, bool* value)
{
    const int colors = *value ? 2 : 0;
    if (*value)
    {
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, MainHoveredColor);
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, MainActiveColor);
    }
    // without a border, an empty one is hard to see
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, *value ? 0 : 2 * GetPixelSize());
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(255, 255, 255, 70));
    const bool pressed = ImGui::Checkbox(label, value);
    ImGui::PopStyleColor(1 + colors);
    ImGui::PopStyleVar();
    return pressed;
}

// the value is next to it, as the handle would cover it
static inline void ThemeSlider(const char* name, float* value, float min, float max, const char* format)
{
    char number[32], label[128];
    snprintf(number, sizeof(number), format, *value);
    snprintf(label, sizeof(label), "%s  %s###%s", number, name, name);
    ImGui::SliderFloat(label, value, min, max, "", ImGuiSliderFlags_NoInput);
}

// imgui's Combo(), but its rows are as high as other controls, with the same space on all sides
template<typename F> static inline void ThemeCombo(const char* id, int* value, int count, F&& get_name)
{
    static constexpr float space = 4;
    const float row_space = ControlHeight - ImGui::GetFontSize(); // half of it is above the text
    ImGui::PushStyleVarY(ImGuiStyleVar_WindowPadding, space + row_space / 2);
    const bool is_open = ImGui::BeginCombo(id, get_name(*value));
    ImGui::PopStyleVar();
    if (!is_open)
        return;
    ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, row_space);
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableRounding, ImGui::GetStyle().PopupRounding - space);
    for (int i = 0; i < count; i++)
    {
        if (ImGui::Selectable(get_name(i), i == *value))
            *value = i;
        if (i == *value)
            ImGui::SetItemDefaultFocus();
    }
    ImGui::PopStyleVar(2);
    ImGui::EndCombo();
}

static inline void SmallHint(const char* text)
{
    ImGui::PushFont(nullptr, SmallText);
    ImGui::PushStyleColor(ImGuiCol_Text, DimColor);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// two pixels thick, from pos down
static inline void DrawLine(ImVec2 pos, float width)
{
    ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + 2 * GetPixelSize()), LineColor);
}

// imgui's own is thinner than those between rows, and at least 1 high, which would move everything below it by half a pixel
static inline void Separator()
{
    DrawLine(ImGui::GetCursorScreenPos(), ImGui::GetContentRegionAvail().x);
    ImGui::Dummy(ImVec2(0, 0));
}

// a name and a smaller text below it if there is one, from start to end of a row
static inline void DrawRowText(ImVec2 pos, float width, float start, float end, ImU32 color, const char* name, const char* text)
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 name_pos(pos.x + start, pos.y + (*text != 0 ? 9 : (RowHeight - ImGui::GetFontSize()) / 2)), name_end(pos.x + end, pos.y + RowHeight);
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
    if (!ImGui::IsItemActive() || !ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        return;
    ImGuiWindow* list = ImGui::GetCurrentWindow();
    const float wanted = list->Scroll.y - ImGui::GetIO().MouseDelta.y, y = ImClamp(wanted, 0.0f, list->ScrollMax.y);
    ImGui::SetScrollY(list, y);
    // at its end, the window around it goes on
    if (ImGuiWindow* window = list->ParentWindow)
        ImGui::SetScrollY(window, window->Scroll.y + wanted - y);
}

// the part of a row that isn't a button
static inline void DragArea(float width)
{
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::InvisibleButton("drag", ImVec2(width, RowHeight));
    ImGui::PopItemFlag();
    DragList();
}

// the finger that let go of an item just now dragged the list, and didn't tap
static inline bool WasDragged()
{
    const ImGuiIO& io = ImGui::GetIO();
    return ImGui::IsMouseReleased(ImGuiMouseButton_Left) && io.MouseDragMaxDistanceSqr[0] >= io.MouseDragThreshold * io.MouseDragThreshold;
}

// only the selected row is blue. a finger can drag the list without choosing a row
static inline bool ThemeListItem(const char* label, ImVec2 size, bool selected, bool select_on_focus = false)
{
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableRounding, ImGui::GetStyle().FrameRounding);
    if (!selected)
    {
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImGui::GetStyleColorVec4(ImGuiCol_FrameBgHovered));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive));
    }
    const bool pressed = ImGui::Selectable(label, selected, ImGuiSelectableFlags_None, size) && !WasDragged();
    ImGui::PopStyleColor(selected ? 0 : 2);
    ImGui::PopStyleVar();
    DragList();
    // a touch gives the item focus too, even at the start of a drag
    return pressed || (select_on_focus && ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible);
}

// when the item that has the focus is gone, but comes back. otherwise the first one gets it
static inline void KeepFocus() { ImGui::GetCurrentContext()->NavIdIsAlive = true; }

// what a list needs in addition to its rows
static inline float GetScrollbarSpace(float rows, float shown_rows) { return rows > shown_rows ? Gap + ImGui::GetStyle().ScrollbarSize : 0; }

// call it at the start of a list. once it's scrolled, the line of its first row is gone, and rows would touch what is above it
static inline void DrawListTop(float width)
{
    if (ImGui::GetScrollY() > 0)
        DrawLine(ImGui::GetWindowPos(), width);
}

// for rows of RowHeight. those that a search hides keep their space, so that the window doesn't move
static inline void BeginList(const char* name, float width, int rows, float shown_rows, int hidden_rows = 0)
{
    // ends at the buttons of the last row, the window has its own space below them
    const auto get_height = [](int count) { return count * RowHeight - (RowHeight - ControlHeight) / 2; };
    ImGui::SetNextWindowContentSize(ImVec2(0, get_height(rows)));
    ImGui::BeginChild(name, ImVec2(width, std::min(get_height(rows + hidden_rows), shown_rows * RowHeight)), ImGuiChildFlags_NavFlattened);
    // imgui scrolls up to the buttons of the first row, but not to its top
    if (ImGui::GetCurrentContext()->NavJustMovedToId != 0 && ImGui::GetScrollY() < (RowHeight - ControlHeight) / 2)
        ImGui::SetScrollY(0);
    DrawListTop(width - GetScrollbarSpace(rows + hidden_rows, shown_rows));
    // highlights are a bit wider than the list, and the last row is a bit lower
    const ImRect clip = ImGui::GetCurrentWindow()->ClipRect;
    const bool is_at_end = ImGui::GetScrollY() >= ImGui::GetScrollMaxY();
    ImGui::PushClipRect(ImVec2(clip.Min.x - RowSpace, clip.Min.y), ImVec2(clip.Max.x + RowSpace, clip.Max.y + (is_at_end ? RowSpace : 0)), false);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
}

static inline void EndList()
{
    ImGui::PopStyleVar();
    ImGui::PopClipRect();
    ImGui::EndChild();
}

static inline void DrawHighlight(const ImRect& row, ImGuiID id, bool is_filled)
{
    static constexpr float inset = (RowHeight - ControlHeight) / 2 - RowSpace;
    const ImRect box(row.Min.x - RowSpace, row.Min.y + inset, row.Max.x + RowSpace, row.Max.y - inset);
    const float rounding = ImGui::GetStyle().WindowRounding;
    // imgui scrolls to the button in a row, so the highlight can start above the list, or end below it
    const ImRect clip = ImGui::GetCurrentWindow()->ClipRect;
    ImGui::PushClipRect(ImVec2(clip.Min.x, clip.Min.y - RowSpace), ImVec2(clip.Max.x, clip.Max.y + RowSpace), false);
    if (is_filled)
        ImGui::GetWindowDrawList()->AddRectFilled(box.Min, box.Max, ImGui::GetColorU32(ImGuiCol_FrameBgHovered), rounding);
    ImGui::RenderNavCursor(box, id, ImGuiNavRenderCursorFlags_Compact, rounding);
    ImGui::PopClipRect();
}

static inline bool RowButton(ImVec2 size, bool can_press)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    // as high as the button next to it, or up and down go from that one to the row
    const float space = (RowHeight - ControlHeight) / 2;
    const ImRect box(pos, ImVec2(pos.x + size.x, pos.y + size.y)), nav_box(pos.x, pos.y + space, pos.x + size.x, pos.y + size.y - space);
    const ImGuiID id = ImGui::GetID("row");
    ImGui::ItemSize(size);
    if (!ImGui::ItemAdd(box, id, &nav_box))
        return false;
    bool hovered, held;
    const bool pressed = ImGui::ButtonBehavior(box, id, &hovered, &held);
    DrawHighlight(box, id, can_press && (held || hovered));
    return pressed && can_press && !WasDragged();
}

static inline void EndRow(ImVec2 start)
{
    ImGui::SetCursorPos(ImVec2(start.x, start.y + RowHeight));
    ImGui::Dummy(ImVec2(0, 0));
}

// b does the same
static inline bool BackButton(const char* label, float width)
{
    const bool pressed = IconButton(label, width, 0xE0E1);
    return pressed || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false);
}

// the button is drawn after everything else, so that a controller starts below it
template<typename F> static inline bool DrawPage(float width, float button_width, ImU32 color, const char* title, const char* text, const char* button, F&& draw)
{
    // the button starts where other pages do
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - (RowHeight - ControlHeight) / 2);
    const ImVec2 start = ImGui::GetCursorPos();
    DrawRowText(ImGui::GetCursorScreenPos(), 0, 0, width - button_width - Gap, color, title, text);
    ImGui::SetCursorPos(ImVec2(start.x, start.y + RowHeight));
    draw();
    const ImVec2 after = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(start.x + width - button_width, start.y + (RowHeight - ControlHeight) / 2));
    const bool pressed = BackButton(button, button_width);
    ImGui::SetCursorPos(ImVec2(after.x, after.y - ImGui::GetStyle().ItemSpacing.y));
    ImGui::Dummy(ImVec2(0, 0));
    return pressed;
}

// a row with the name on the left and space for its control on the right. true if the name was tapped
static inline bool BeginSetting(const char* name, float width, float control_width)
{
    const ImVec2 start = ImGui::GetCursorPos();
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    const bool tapped = ImGui::InvisibleButton(name, ImVec2(width - control_width, ControlHeight));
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

static inline std::string GetSizeText(uint64_t size)
{
    char text[32];
    if (size < 1000000)
        snprintf(text, sizeof(text), "%.1f KB", size / 1e3);
    else
        snprintf(text, sizeof(text), size < 1000000000 ? "%.1f MB" : "%.2f GB", size < 1000000000 ? size / 1e6 : size / 1e9);
    return text;
}
