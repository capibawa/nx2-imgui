#pragma once
#include "controls.h"
#include <algorithm>
#include <string.h>

namespace Theme
{
// a row of a list, or the top of a page. what it says is shown as it is, also with a ##
struct RowInfo
{
    const char* Name;
    const char* Text = "";          // a smaller one below it
    ImU32       Color = DimColor;   // of that
    bool        HasDot = false;     // in that color, before both. for what can be on or off
    bool        IsDisabled = false; // can't be pressed, but a finger can still scroll the list by it
    const char* Id = nullptr;       // for imgui, if the name can change or isn't the only one. "" if ImGui::PushID() around it is enough
};

namespace Detail
{
inline constexpr float HighlightHeight = 52; // of a row
inline constexpr float HighlightSpace = (HighlightHeight - ControlHeight) / 2; // above and below what can be pressed
inline constexpr float RowGap = RowPadding + 6; // from what is in a row to what is next to its highlight

// for the marks of a row. two lines of text are in the middle of it
inline float GetMarkOffset(const RowInfo& row) { return *row.Text != 0 ? 0 : LetterOffset; }

// a name and a smaller text below it if there is one, from start to end of a row
inline void DrawRowText(ImVec2 pos, float width, float start, float end, ImU32 color, const char* name, const char* text)
{
    const float x = pos.x + start, y = pos.y + (*text != 0 ? 9 : (RowHeight - ImGui::GetFontSize()) / 2);
    DrawLine(pos, width);
    DrawText(ImVec2(x, y), end - start, name);
    if (!*text)
        return;
    ImGui::PushFont(nullptr, SmallTextSize);
    Theme::DrawText(ImVec2(x, pos.y + 33), end - start, text, color);
    ImGui::PopFont();
}

inline void DrawRowInfo(const RowInfo& row, ImVec2 pos, float line_width, float end)
{
    if (row.HasDot)
        DrawStatusDot(ImVec2(pos.x + 8, pos.y + RowHeight / 2 + GetMarkOffset(row)), row.Color);
    DrawRowText(pos, line_width, row.HasDot ? 28 : 0, end, row.Color, row.Name, row.Text);
}

inline void PushRowId(const RowInfo& row)
{
    const char* id = row.Id != nullptr ? row.Id : row.Name;
    ImGui::PushOverrideID(ImHashData(id, strlen(id), ImGui::GetCurrentWindow()->IDStack.back()));
}

// the part of a row that isn't a button
inline void DragArea(float width)
{
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::InvisibleButton("drag", ImVec2(width, RowHeight));
    ImGui::PopItemFlag();
    DragList();
}

inline void DrawHighlight(const ImRect& row, ImGuiID id, bool is_filled)
{
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (!is_filled && !(g.NavId == id && g.NavCursorVisible))
        return;
    static constexpr float inset = (RowHeight - HighlightHeight) / 2;
    const ImRect box(row.Min.x - RowPadding, row.Min.y + inset, row.Max.x + RowPadding, row.Max.y - inset);
    // imgui scrolls to the button, so the highlight can extend beyond the list
    const ImRect clip = ImGui::GetCurrentWindow()->ClipRect;
    ImGui::PushClipRect(ImVec2(clip.Min.x, clip.Min.y - HighlightSpace), ImVec2(clip.Max.x, clip.Max.y + HighlightSpace), false);
    DrawFocus(ImGui::GetWindowDrawList(), box, g.ActiveId == id);
    ImGui::PopClipRect();
}

inline bool RowButton(ImVec2 size, bool can_press)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImRect box(pos, ImVec2(pos.x + size.x, pos.y + size.y));
    const ImGuiID id = ImGui::GetID("row");
    // as high as the button next to it, or up and down go from that one to the row
    bool highlighted;
    const bool pressed = FlatButtonBehavior(id, box, (RowHeight - ControlHeight) / 2, &highlighted);
    if (ImGui::IsItemVisible())
        DrawHighlight(box, id, can_press && highlighted);
    return pressed && can_press;
}

inline void EndRow(ImVec2 start, float width = 0)
{
    ImGui::SetCursorPos(ImVec2(start.x, start.y + RowHeight));
    ImGui::Dummy(ImVec2(width, 0));
}

// what is at the right side of a row
template<typename F> inline void DrawControls(ImVec2 start, float x, float width, F&& draw)
{
    ImGui::SetCursorPos(ImVec2(start.x + x, start.y + (RowHeight - ControlHeight) / 2));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Gap, 0)); // rows have none
    ImGui::PushItemWidth(width);
    draw();
    ImGui::PopItemWidth();
    ImGui::PopStyleVar();
}

inline float GetRowEnd(float width, float controls_width) { return width - (controls_width > 0 ? controls_width + RowGap : 0); }

struct NoControls { void operator()() const {} };

// draw_mark gets the right side and the middle of what can be pressed
template<typename M, typename F> inline bool PressRow(const RowInfo& row, bool is_chosen, float mark_width, M&& draw_mark, float controls_width, F&& draw)
{
    const ImVec2 start = ImGui::GetCursorPos(), pos = ImGui::GetCursorScreenPos();
    const float width = ImGui::CalcItemWidth(), end = GetRowEnd(width, controls_width);
    ImGuiContext& g = *ImGui::GetCurrentContext();
    PushRowId(row);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, row.IsDisabled);
    const bool pressed = RowButton(ImVec2(end, RowHeight), !row.IsDisabled);
    ImGui::PopItemFlag();
    const ImGuiLastItemData item = g.LastItemData;
    // a controller can move to an offscreen row or one of its buttons
    if (ImGui::IsItemVisible())
    {
        ImGui::BeginDisabled(row.IsDisabled);
        draw_mark(ImVec2(pos.x + end, pos.y + RowHeight / 2));
        ImGui::EndDisabled();
        if (row.IsDisabled || is_chosen)
            ImGui::PushStyleColor(ImGuiCol_Text, row.IsDisabled ? DimColor : AccentColor);
        DrawRowInfo(row, pos, width, end - mark_width);
        if (row.IsDisabled || is_chosen)
            ImGui::PopStyleColor();
    }
    if (controls_width > 0)
        DrawControls(start, width - controls_width, controls_width, draw);
    ImGui::PopID();
    EndRow(start);
    g.LastItemData = item;
    return pressed;
}

// ends at the buttons of the last row, the window has its own space below them
inline float GetListHeight(int rows) { return rows * RowHeight - (RowHeight - ControlHeight) / 2; }
}

// when the item that has the focus is gone, but comes back. otherwise the first one gets it
inline void KeepFocus() { ImGui::GetCurrentContext()->NavIdIsAlive = true; }

// what a list needs in addition to its rows. the highlight goes to the end of it, and the scrollbar is next to that
inline float GetScrollbarSpace(float rows, float shown_rows) { return rows > shown_rows ? RowPadding : 0; }

// call it at the start of a BeginScrollArea(). once it's scrolled, the line of its first row is gone, and rows would touch what is above it
inline void DrawListTop(float width)
{
    if (ImGui::GetScrollY() > 0)
        DrawLine(ImGui::GetWindowPos(), width);
}

namespace Detail
{
inline void BeginList(const char* name, float width, float row_width, int rows, float shown_rows, int hidden_rows, float item_width)
{
    // without rows, all of it is left for a Placeholder()
    ImGui::SetNextWindowContentSize(ImVec2(0, rows > 0 ? GetListHeight(rows) : 0));
    BeginScrollArea(name, ImVec2(width, std::min(GetListHeight(rows + hidden_rows), shown_rows * RowHeight)));
    // imgui scrolls up to the buttons of the first row, but not to its top
    if (ImGui::GetCurrentContext()->NavJustMovedToId != 0 && ImGui::GetScrollY() < (RowHeight - ControlHeight) / 2)
        ImGui::SetScrollY(0);
    // near a row boundary its own separator is enough
    const float scrolled = fmodf(ImGui::GetScrollY(), RowHeight);
    if (scrolled > 0 && RowHeight - scrolled > (RowHeight - ControlHeight) / 2)
        DrawListTop(row_width);
    // the highlight of the last row is a bit lower than the list
    const ImRect clip = ImGui::GetCurrentWindow()->ClipRect;
    const bool is_at_end = ImGui::GetScrollY() >= ImGui::GetScrollMaxY();
    ImGui::PushClipRect(clip.Min, ImVec2(clip.Max.x, clip.Max.y + (is_at_end ? HighlightSpace : 0)), false);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::PushItemWidth(item_width);
}
}

// for rows of this width. more than shown_rows can be scrolled, and the scrollbar makes the list wider than the rows.
// those that a search hides keep their space, so that the window doesn't move. always ends with EndList()
inline void BeginList(const char* name, float width, int rows, float shown_rows, int hidden_rows = 0)
{
    Detail::BeginList(name, width + GetScrollbarSpace(rows + hidden_rows, shown_rows), width, rows, shown_rows, hidden_rows, width);
}

inline void EndList()
{
    ImGui::PopItemWidth();
    ImGui::PopStyleVar();
    ImGui::PopClipRect();
    EndScrollArea();
}

// instead of a list without rows. it's as high as one, so that the window doesn't get smaller with the last row
inline void EmptyList(const char* name, float width, const char* text = "")
{
    ImGui::PushStyleColor(ImGuiCol_Text, DimColor);
    Detail::DrawRowText(ImGui::GetCursorScreenPos(), width, 0, width, DimColor, name, text);
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(width, Detail::GetListHeight(1)));
}

// ---- rows between BeginList() and EndList(). anywhere else, their width is that of ImGui::SetNextItemWidth().
// draw() is for the controls at the right side, which need controls_width together. they are next to each other with ImGui::SameLine()

// nothing but its controls can be pressed
template<typename F> inline void Row(const RowInfo& row, float controls_width, F&& draw)
{
    const ImVec2 start = ImGui::GetCursorPos(), pos = ImGui::GetCursorScreenPos();
    const float width = ImGui::CalcItemWidth(), end = Detail::GetRowEnd(width, controls_width);
    ImGuiContext& g = *ImGui::GetCurrentContext();
    Detail::PushRowId(row);
    if (ImGui::IsRectVisible(ImVec2(width, RowHeight)))
        Detail::DrawRowInfo(row, pos, width, end);
    Detail::DragArea(end);
    Detail::DrawControls(start, width - controls_width, controls_width, draw);
    ImGui::PopID();
    const ImGuiLastItemData item = g.LastItemData;
    Detail::EndRow(start);
    g.LastItemData = item;
}

// these are true if the row was pressed, and after them it's the last item for imgui

// opens something
template<typename F = Detail::NoControls> inline bool RowLink(const RowInfo& row, float controls_width = 0, F&& draw = F())
{
    return Detail::PressRow(row, false, 24, [&](ImVec2 end) { DrawChevron(ImVec2(end.x - 4, end.y + Detail::GetMarkOffset(row)), ImGui::IsItemHovered()); }, controls_width, draw);
}

// doesn't change it itself, like Switch(label, is_on)
template<typename F = Detail::NoControls> inline bool RowSwitch(const RowInfo& row, bool is_on, float controls_width = 0, F&& draw = F())
{
    return Detail::PressRow(row, false, SwitchSize.x + Gap, [=](ImVec2 end) { DrawSwitch(ImVec2(end.x - SwitchSize.x / 2, end.y), is_on); }, controls_width, draw);
}

// one of them is chosen
template<typename F = Detail::NoControls> inline bool RowChoice(const RowInfo& row, bool is_chosen, float controls_width = 0, F&& draw = F())
{
    static constexpr float size = 16;
    const auto draw_mark = [=](ImVec2 end)
    {
        if (is_chosen)
            ImGui::RenderCheckMark(ImGui::GetWindowDrawList(), ImVec2(end.x - size, end.y - size / 2), ImGui::GetColorU32(AccentColor), size);
    };
    return Detail::PressRow(row, is_chosen, size + Gap, draw_mark, controls_width, draw);
}

// ---- the parts of a window

// at its top, like a row
template<typename F = Detail::NoControls> inline void Header(const RowInfo& row, float width, float controls_width = 0, F&& draw = F())
{
    // its controls start where the first item of other windows does
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - (RowHeight - ControlHeight) / 2);
    const ImVec2 start = ImGui::GetCursorPos();
    const float end = Detail::GetRowEnd(width, controls_width);
    Detail::DrawRowInfo(row, ImGui::GetCursorScreenPos(), 0, end);
    Detail::DrawControls(start, width - controls_width, controls_width, draw);
    Detail::EndRow(start, width); // alone, nothing else makes the window that wide
}

// right below a header, if there's more than a footer after it
inline void HeaderLine(float width)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    DrawLine(ImVec2(pos.x, pos.y - ImGui::GetStyle().ItemSpacing.y - 2 * GetPixelSize()), width);
}

namespace Detail
{
template<typename F> inline bool Page(const RowInfo& title, float width, float button_width, const char* button, F&& draw)
{
    static constexpr float space = (RowHeight - ControlHeight) / 2;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - space);
    const ImVec2 start = ImGui::GetCursorPos();
    DrawRowInfo(title, ImGui::GetCursorScreenPos(), 0, width - button_width - Gap);
    ImGui::SetCursorPos(ImVec2(start.x, start.y + RowHeight));
    draw();
    // it's drawn after everything else, so that a controller starts below it
    const ImVec2 after = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(start.x + width - button_width, start.y + space));
    const bool pressed = BackButton(button, ImVec2(button_width, ControlHeight));
    ImGui::SetCursorPos(ImVec2(after.x, after.y - ImGui::GetStyle().ItemSpacing.y));
    ImGui::Dummy(ImVec2(0, 0));
    return pressed;
}
}

// with a button to go back at its top, b does the same. true if it was pressed
template<typename F> inline bool Page(const RowInfo& title, float width, F&& draw, const char* back = "Back")
{
    const float button_width = ImMax(96.0f, Detail::GetButtonWidth(back, Detail::GetKeyInfo(ImGuiKey_GamepadFaceDown).Icon));
    return Detail::Page(title, width, button_width, back, draw);
}

// a bar at the bottom of a window that doesn't scroll. nothing can be below it
template<typename F> inline void Footer(F&& draw)
{
    static constexpr float space = (RowHeight - ControlHeight) / 2;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImVec2 start = ImGui::GetCursorPos();
    const ImVec2 pos(window->Pos.x, ImGui::GetCursorScreenPos().y), end(window->Pos.x + window->Size.x, pos.y + RowHeight);
    ImGui::PushClipRect(pos, end, false);
    ImGui::GetWindowDrawList()->AddRectFilled(pos, end, Detail::PanelColor, ImGui::GetStyle().WindowRounding, ImDrawFlags_RoundCornersBottom);
    DrawLine(pos, window->Size.x);
    ImGui::PopClipRect();
    ImGui::SetCursorPos(ImVec2(start.x, start.y + space));
    draw();
    // the window adds its own space below, which is more than this has
    window->DC.CursorMaxPos.y = end.y - ImGui::GetStyle().WindowPadding.y;
    ImGui::SetCursorPos(start); // or what is drawn after it would make the window higher again
}

// one or two lines, without pushing the footer buttons out of view
inline void FooterHint(const char* text, float width, ImU32 color = DimColor)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const char* next = strchr(text, '\n');
    ImGui::PushFont(nullptr, SmallTextSize);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    const float height = ImGui::GetFontSize(), y = pos.y + ControlHeight / 2 - (next ? height : height / 2);
    Detail::DrawText(ImVec2(pos.x, y), width, text, next);
    if (next)
        Detail::DrawText(ImVec2(pos.x, y + height), width, next + 1);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::SetCursorScreenPos(ImVec2(pos.x + width + Gap, pos.y));
}

// like ImGui::Selectable(), for lists of one line each. a finger can scroll them without choosing one.
// with ImGuiSelectableFlags_SelectOnNav, moving there with a controller or touching it is enough
inline bool Selectable(const char* label, bool selected = false, ImGuiSelectableFlags flags = 0, ImVec2 size = ImVec2(0, 0))
{
    const bool select_on_focus = flags & ImGuiSelectableFlags_SelectOnNav, is_dragging = Detail::IsDragging();
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableRounding, ImGui::GetStyle().FrameRounding);
    // imgui extends the highlight by half of it at each side
    if (size.x == 0)
        ImGui::PushStyleVarX(ImGuiStyleVar_ItemSpacing, 16);
    // a marked one stays distinct with the highlight
    if (select_on_focus)
        ImGui::PushStyleColor(ImGuiCol_Header, HighlightColor);
    else if (selected)
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, Detail::ChosenHoveredColor);
    if (is_dragging)
        for (const ImGuiCol color : { ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive })
            ImGui::PushStyleColor(color, selected ? ImGui::GetStyleColorVec4(ImGuiCol_Header) : ImVec4(0, 0, 0, 0));
    const bool pressed = ImGui::Selectable(label, selected, flags & ~ImGuiSelectableFlags_SelectOnNav, size) && !WasDragged();
    ImGui::PopStyleColor((select_on_focus || selected ? 1 : 0) + (is_dragging ? 2 : 0));
    ImGui::PopStyleVar(size.x == 0 ? 2 : 1);
    DragList();
    // a touch gives the item focus too, even at the start of a drag
    return pressed || (select_on_focus && ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible);
}
}
