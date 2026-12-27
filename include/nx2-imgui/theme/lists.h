#pragma once
#include "style.h"

namespace Theme
{
// a name and a smaller text below it if there is one, from start to end of a row
inline void DrawRowText(ImVec2 pos, float width, float start, float end, ImU32 color, const char* name, const char* text)
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 name_pos(pos.x + start, pos.y + (*text != 0 ? 9 : (RowHeight - ImGui::GetFontSize()) / 2)), name_end(pos.x + end, pos.y + RowHeight);
    DrawLine(pos, width);
    ImGui::RenderTextEllipsis(list, name_pos, name_end, name_end.x, name, name + strlen(name), nullptr); // or it would end at a ##
    if (!*text)
        return;
    ImGui::PushFont(nullptr, SmallText);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::RenderTextEllipsis(list, ImVec2(name_pos.x, pos.y + 33), name_end, name_end.x, text, text + strlen(text), nullptr);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// call it after an item, then the list can be dragged by it. imgui itself only has the scrollbar.
// rows, buttons and switches from here do that already
inline void DragList()
{
    if (!ImGui::IsItemActive() || !ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        return;
    ImGuiWindow* list = ImGui::GetCurrentWindow();
    const float wanted = list->Scroll.y - ImGui::GetIO().MouseDelta.y, y = ImClamp(wanted, 0.0f, list->ScrollMax.y);
    ImGui::SetScrollY(list, y);
    // at its end, the window around it goes on. the parent of a popup is only behind it
    if (list->Flags & ImGuiWindowFlags_ChildWindow)
        ImGui::SetScrollY(list->ParentWindow, list->ParentWindow->Scroll.y + wanted - y);
}

// the part of a row that isn't a button
inline void DragArea(float width)
{
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::InvisibleButton("drag", ImVec2(width, RowHeight));
    ImGui::PopItemFlag();
    DragList();
}

// the finger that let go of an item just now dragged the list, and didn't tap
inline bool WasDragged()
{
    const ImGuiIO& io = ImGui::GetIO();
    return ImGui::IsMouseReleased(ImGuiMouseButton_Left) && io.MouseDragMaxDistanceSqr[0] >= io.MouseDragThreshold * io.MouseDragThreshold;
}

namespace Detail
{
inline void DrawFocus(ImDrawList* list, const ImRect& box, bool held)
{
    list->AddRectFilled(box.Min, box.Max, held ? MainActiveColor : HighlightColor, ControlRadius);
    list->AddRect(box.Min, box.Max, AccentColor, ControlRadius, 2.6f);
}

// a finger that scrolls a list doesn't press what it started on, so that must not look pressed
inline bool IsDragging() { return ImGui::IsMouseDragging(ImGuiMouseButton_Left) || WasDragged(); }

inline bool FlatButtonBehavior(ImGuiID id, const ImRect& box, float nav_space, bool* highlighted)
{
    ImRect nav = box;
    nav.Expand(ImVec2(0, -nav_space));
    ImGui::ItemSize(box.GetSize());
    *highlighted = false;
    if (!ImGui::ItemAdd(box, id, &nav))
        return false;
    bool hovered, held;
    const bool pressed = ImGui::ButtonBehavior(box, id, &hovered, &held);
    DragList();
    *highlighted = (hovered || held) && !IsDragging();
    return pressed && !WasDragged();
}
}

// inset the highlight without shrinking the touch target
inline bool FlatButton(const char* label, ImVec2 size, ImVec2 inset, bool* highlighted)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImRect box(pos, ImVec2(pos.x + size.x, pos.y + size.y));
    const bool pressed = Detail::FlatButtonBehavior(ImGui::GetID(label), box, 0, highlighted);
    if (*highlighted)
    {
        box.Expand(ImVec2(-inset.x, -inset.y));
        Detail::DrawFocus(ImGui::GetWindowDrawList(), box, ImGui::IsItemActive());
    }
    return pressed;
}

// a marked item stays distinct when focused. a finger can drag without choosing a row
inline bool ListItem(const char* label, ImVec2 size, bool selected, bool select_on_focus = false)
{
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableRounding, ImGui::GetStyle().FrameRounding);
    if (select_on_focus)
        ImGui::PushStyleColor(ImGuiCol_Header, HighlightColor);
    else if (selected)
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, MainHoveredColor);
    const bool is_dragging = Detail::IsDragging();
    if (is_dragging)
        for (const ImGuiCol color : { ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive })
            ImGui::PushStyleColor(color, selected ? ImGui::GetStyleColorVec4(ImGuiCol_Header) : ImVec4(0, 0, 0, 0));
    const bool pressed = ImGui::Selectable(label, selected, ImGuiSelectableFlags_None, size) && !WasDragged();
    ImGui::PopStyleColor((select_on_focus || selected ? 1 : 0) + (is_dragging ? 2 : 0));
    ImGui::PopStyleVar();
    DragList();
    // a touch gives the item focus too, even at the start of a drag
    return pressed || (select_on_focus && ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible);
}

// a button in a row of a list. a finger can scroll the list by it, and then it isn't pressed
inline bool ListButton(const char* label, ImVec2 size, bool is_danger = false)
{
    const bool is_dragging = Detail::IsDragging();
    if (is_danger)
        for (const auto& entry : Detail::DangerColors)
            ImGui::PushStyleColor(entry.Id, entry.Color);
    if (is_dragging)
        for (const ImGuiCol color : { ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive })
            ImGui::PushStyleColor(color, ImGui::GetStyleColorVec4(ImGuiCol_Button));
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor((is_danger ? IM_COUNTOF(Detail::DangerColors) : 0) + (is_dragging ? 2 : 0));
    DragList();
    return pressed && !WasDragged();
}

// when the item that has the focus is gone, but comes back. otherwise the first one gets it
inline void KeepFocus() { ImGui::GetCurrentContext()->NavIdIsAlive = true; }

// what a list needs in addition to its rows
inline float GetScrollbarSpace(float rows, float shown_rows) { return rows > shown_rows ? Gap + ImGui::GetStyle().ScrollbarSize : 0; }

// call it at the start of a list. once it's scrolled, the line of its first row is gone, and rows would touch what is above it
inline void DrawListTop(float width)
{
    if (ImGui::GetScrollY() > 0)
        DrawLine(ImGui::GetWindowPos(), width);
}

// for rows of RowHeight. those that a search hides keep their space, so that the window doesn't move
inline void BeginList(const char* name, float width, int rows, float shown_rows, int hidden_rows = 0)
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

// the same for rows of a fixed width. a scrollbar makes the list wider instead of covering a part of them. ends with EndList() too
inline void BeginRowList(const char* name, float row_width, int rows, float shown_rows, int hidden_rows = 0)
{
    BeginList(name, row_width + GetScrollbarSpace(rows + hidden_rows, shown_rows), rows, shown_rows, hidden_rows);
}

inline void EndList()
{
    ImGui::PopStyleVar();
    ImGui::PopClipRect();
    ImGui::EndChild();
}

inline void DrawHighlight(const ImRect& row, ImGuiID id, bool is_filled)
{
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (!is_filled && !(g.NavId == id && g.NavCursorVisible))
        return;
    static constexpr float inset = (RowHeight - ControlHeight) / 2 - RowSpace;
    const ImRect box(row.Min.x - RowSpace, row.Min.y + inset, row.Max.x + RowSpace, row.Max.y - inset);
    // imgui scrolls to the button, so the highlight can extend beyond the list
    const ImRect clip = ImGui::GetCurrentWindow()->ClipRect;
    ImGui::PushClipRect(ImVec2(clip.Min.x, clip.Min.y - RowSpace), ImVec2(clip.Max.x, clip.Max.y + RowSpace), false);
    Detail::DrawFocus(ImGui::GetWindowDrawList(), box, g.ActiveId == id);
    ImGui::PopClipRect();
}

inline bool RowButton(ImVec2 size, bool can_press)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImRect box(pos, ImVec2(pos.x + size.x, pos.y + size.y));
    const ImGuiID id = ImGui::GetID("row");
    // as high as the button next to it, or up and down go from that one to the row
    bool highlighted;
    const bool pressed = Detail::FlatButtonBehavior(id, box, (RowHeight - ControlHeight) / 2, &highlighted);
    if (ImGui::IsItemVisible())
        DrawHighlight(box, id, can_press && highlighted);
    return pressed && can_press;
}

inline void EndRow(ImVec2 start)
{
    ImGui::SetCursorPos(ImVec2(start.x, start.y + RowHeight));
    ImGui::Dummy(ImVec2(0, 0));
}

// b does the same
inline bool BackButton(const char* label, float width)
{
    const bool pressed = IconButton(label, width, 0xE0E1);
    return pressed || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false);
}

// the button is drawn after everything else, so that a controller starts below it
template<typename F> inline bool DrawPage(float width, float button_width, ImU32 color, const char* title, const char* text, const char* button, F&& draw)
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
}
