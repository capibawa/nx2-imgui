#pragma once
#include "controls.h"
#include <algorithm>
#include <string.h>

namespace Theme
{
// a row of a list, or the top of a page. the texts are shown as they are, even with a ##
struct RowInfo
{
    const char* Name;
    const char* Text = "";          // smaller, below the name
    ImU32       Color = DimColor;   // of Text and the dot
    bool        HasDot = false;     // a dot before the name, for things that can be on or off
    bool        IsDisabled = false; // can't be pressed, but a finger can still scroll from it
    const char* Id = nullptr;       // if the name can change or isn't unique. "" if you call ImGui::PushID() around the row
};

namespace Detail
{
inline constexpr float HighlightHeight = 52;
inline constexpr float HighlightSpace = (HighlightHeight - ControlHeight) / 2; // above and below the buttons in a row
inline constexpr float RowGap = RowPadding + 6; // between a row's text and the buttons next to its highlight

// two lines of text are centered in the row, but the letters of a single one are a bit lower
inline float GetMarkOffset(const RowInfo& row) { return *row.Text != 0 ? 0 : LetterOffset; }

inline void DrawRowText(ImVec2 pos, float start, float end, ImU32 color, const char* name, const char* text)
{
    const float x = pos.x + start, y = pos.y + (*text != 0 ? 9 : (RowHeight - ImGui::GetFontSize()) / 2);
    DrawText(ImVec2(x, y), end - start, name);
    if (!*text)
        return;
    ImGui::PushFont(nullptr, SmallTextSize);
    Theme::DrawText(ImVec2(x, pos.y + 33), end - start, text, color);
    ImGui::PopFont();
}

inline void DrawRowInfo(const RowInfo& row, ImVec2 pos, float end)
{
    if (row.HasDot)
        DrawStatusDot(ImVec2(pos.x + 8, pos.y + RowHeight / 2 + GetMarkOffset(row)), row.Color);
    DrawRowText(pos, row.HasDot ? 28 : 0, end, row.Color, row.Name, row.Text);
}

inline void PushRowId(const RowInfo& row)
{
    const char* id = row.Id != nullptr ? row.Id : row.Name;
    ImGui::PushOverrideID(ImHashData(id, strlen(id), ImGui::GetCurrentWindow()->IDStack.back()));
}

// lets a finger scroll from the part of a row without buttons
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
    // imgui only scrolls until the button is visible, and the highlight is higher than that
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
    // as high as the buttons next to it, or up and down would go from a button to its own row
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

template<typename F> inline void DrawControls(ImVec2 start, float x, float width, F&& draw)
{
    ImGui::SetCursorPos(ImVec2(start.x + x, start.y + (RowHeight - ControlHeight) / 2));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Gap, 0)); // BeginList() sets it to 0
    ImGui::PushItemWidth(width);
    draw();
    ImGui::PopItemWidth();
    ImGui::PopStyleVar();
}

inline float GetRowEnd(float width, float controls_width) { return width - (controls_width > 0 ? controls_width + RowGap : 0); }

struct NoControls { void operator()() const {} };

// draw_mark gets the right end of the part that can be pressed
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
    // rows out of view still need their items, so that a controller can get there
    if (ImGui::IsItemVisible())
    {
        ImGui::BeginDisabled(row.IsDisabled);
        draw_mark(ImVec2(pos.x + end, pos.y + RowHeight / 2));
        ImGui::EndDisabled();
        if (row.IsDisabled || is_chosen)
            ImGui::PushStyleColor(ImGuiCol_Text, row.IsDisabled ? DimColor : AccentColor);
        DrawRowInfo(row, pos, end - mark_width);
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

// without the space below the last row's buttons, because the window has some too
inline float GetListHeight(int rows) { return rows * RowHeight - (RowHeight - ControlHeight) / 2; }
}

// call it if the focused item is gone but will be back. otherwise imgui focuses the first one
inline void KeepFocus() { ImGui::GetCurrentContext()->NavIdIsAlive = true; }

// how much wider a list is than its rows if it scrolls, so that the highlight doesn't touch the scrollbar
inline float GetScrollbarSpace(float rows, float shown_rows) { return rows > shown_rows ? RowPadding : 0; }

namespace Detail
{
inline void BeginList(const char* name, float width, int rows, float shown_rows, int hidden_rows, float item_width)
{
    // without rows, a Placeholder() can use all of the space
    ImGui::SetNextWindowContentSize(ImVec2(0, rows > 0 ? GetListHeight(rows) : 0));
    BeginScrollArea(name, ImVec2(width, std::min(GetListHeight(rows + hidden_rows), shown_rows * RowHeight)));
    // imgui stops at the buttons of the first row, a bit before the top
    if (ImGui::GetCurrentContext()->NavJustMovedToId != 0 && ImGui::GetScrollY() < (RowHeight - ControlHeight) / 2)
        ImGui::SetScrollY(0);
    // the highlight of the last row ends a bit below the list
    const ImRect clip = ImGui::GetCurrentWindow()->ClipRect;
    const bool is_at_end = ImGui::GetScrollY() >= ImGui::GetScrollMaxY();
    ImGui::PushClipRect(clip.Min, ImVec2(clip.Max.x, clip.Max.y + (is_at_end ? HighlightSpace : 0)), false);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::PushItemWidth(item_width);
}
}

// width is that of the rows. with more than shown_rows, the list scrolls and gets a bit wider.
// pass the rows that a search hides as hidden_rows, and the window keeps its height. always call EndList()
inline void BeginList(const char* name, float width, int rows, float shown_rows, int hidden_rows = 0)
{
    Detail::BeginList(name, width + GetScrollbarSpace(rows + hidden_rows, shown_rows), rows, shown_rows, hidden_rows, width);
}

inline void EndList()
{
    ImGui::PopItemWidth();
    ImGui::PopStyleVar();
    ImGui::PopClipRect();
    EndScrollArea();
}

// in place of a list without rows. as high as one row, so that the window keeps its height when the last one is deleted
inline void EmptyList(const char* name, float width, const char* text = "")
{
    ImGui::PushStyleColor(ImGuiCol_Text, DimColor);
    Detail::DrawRowText(ImGui::GetCursorScreenPos(), 0, width, DimColor, name, text);
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(width, Detail::GetListHeight(1)));
}

// ---- rows, for between BeginList() and EndList(). elsewhere, ImGui::SetNextItemWidth() sets their width.
// draw() can add controls on the right, with ImGui::SameLine() between them. controls_width is for all of them together

// only its controls can be pressed
template<typename F> inline void Row(const RowInfo& row, float controls_width, F&& draw)
{
    const ImVec2 start = ImGui::GetCursorPos(), pos = ImGui::GetCursorScreenPos();
    const float width = ImGui::CalcItemWidth(), end = Detail::GetRowEnd(width, controls_width);
    ImGuiContext& g = *ImGui::GetCurrentContext();
    Detail::PushRowId(row);
    if (ImGui::IsRectVisible(ImVec2(width, RowHeight)))
        Detail::DrawRowInfo(row, pos, end);
    Detail::DragArea(end);
    Detail::DrawControls(start, width - controls_width, controls_width, draw);
    ImGui::PopID();
    const ImGuiLastItemData item = g.LastItemData;
    Detail::EndRow(start);
    g.LastItemData = item;
}

// these return true if the row was pressed. the row is imgui's last item then, and not its controls

// has an arrow, for opening something
template<typename F = Detail::NoControls> inline bool RowLink(const RowInfo& row, float controls_width = 0, F&& draw = F())
{
    return Detail::PressRow(row, false, 24, [&](ImVec2 end) { DrawChevron(ImVec2(end.x - 4, end.y + Detail::GetMarkOffset(row)), ImGui::IsItemHovered()); }, controls_width, draw);
}

// you have to change is_on yourself, like with Switch(label, is_on)
template<typename F = Detail::NoControls> inline bool RowSwitch(const RowInfo& row, bool is_on, float controls_width = 0, F&& draw = F())
{
    return Detail::PressRow(row, false, SwitchSize.x + Gap, [=](ImVec2 end) { DrawSwitch(ImVec2(end.x - SwitchSize.x / 2, end.y), is_on); }, controls_width, draw);
}

// for a list where one is chosen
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

// a row at the top of the window
template<typename F = Detail::NoControls> inline void Header(const RowInfo& row, float width, float controls_width = 0, F&& draw = F())
{
    // puts the controls where other windows have their first item
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - (RowHeight - ControlHeight) / 2);
    const ImVec2 start = ImGui::GetCursorPos();
    const float end = Detail::GetRowEnd(width, controls_width);
    Detail::DrawRowInfo(row, ImGui::GetCursorScreenPos(), end);
    Detail::DrawControls(start, width - controls_width, controls_width, draw);
    Detail::EndRow(start, width); // a window with only a header still needs its width
}

// a line below Header(), for windows where it's hard to see that something else starts there
inline void HeaderLine(float width)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    DrawLine(ImVec2(pos.x, pos.y - ImGui::GetStyle().ItemSpacing.y - 2 * GetPixelSize()), width);
}

namespace Detail
{
// larger than the name of a row, because it can be the title of the whole window
inline void DrawPageTitle(const RowInfo& title, ImVec2 pos, float width)
{
    const float x = title.HasDot ? 28 : 0;
    if (title.HasDot)
        DrawStatusDot(ImVec2(pos.x + 8, pos.y + RowHeight / 2), title.Color);
    ImGui::PushFont(nullptr, TitleTextSize);
    DrawText(ImVec2(pos.x + x, pos.y + (*title.Text != 0 ? 6 : (RowHeight - TitleTextSize) / 2)), width - x, title.Name);
    ImGui::PopFont();
    ImGui::PushFont(nullptr, SmallTextSize);
    Theme::DrawText(ImVec2(pos.x + x, pos.y + 35), width - x, title.Text, title.Color);
    ImGui::PopFont();
}

// if a page is the first thing in a window, its title goes where the window's title is, or there would be two. with a cross to
// close the window, that place is taken
inline bool CanReplaceTitle()
{
    const ImGuiWindow* window = ImGui::GetCurrentWindow();
    return window->TitleBarHeight == TitleHeight && !window->HasCloseButton && window->DC.CursorPos.y < window->DC.CursorStartPos.y;
}

template<typename F, typename G = NoControls> inline bool Page(const RowInfo& title, float width, float button_width, const char* button, F&& draw,
                                                             float controls_width = 0, G&& draw_controls = G())
{
    static constexpr float space = (RowHeight - ControlHeight) / 2;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const bool replaces_title = CanReplaceTitle();
    // once the window scrolls, its own title is there again, or that place would be empty
    const bool covers_title = replaces_title && window->Scroll.y == 0;
    const ImRect clip = covers_title ? window->Rect() : window->ClipRect;
    // then the space above the button is the same as next to it
    ImGui::SetCursorPosY(replaces_title ? WindowPadding - space : ImGui::GetCursorPosY() - space);
    const ImVec2 start = ImGui::GetCursorPos();
    const float controls = width - button_width - (controls_width > 0 ? controls_width + Gap : 0);
    ImGui::PushClipRect(clip.Min, clip.Max, false);
    if (covers_title)
    {
        const ImRect bar = window->TitleBarRect();
        window->DrawList->AddRectFilled(ImVec2(bar.Min.x + WindowRadius, bar.Min.y + 2), ImVec2(bar.Max.x - WindowRadius, bar.Max.y), ImGui::GetColorU32(ImGuiCol_TitleBgActive));
    }
    const ImVec2 title_pos = ImGui::GetCursorScreenPos();
    // two large titles below each other would look the same
    if (replaces_title || window->TitleBarHeight == 0)
        DrawPageTitle(title, title_pos, controls - Gap);
    else
        DrawRowInfo(title, title_pos, controls - Gap);
    ImGui::PopClipRect();
    ImGui::SetCursorPos(ImVec2(start.x, start.y + RowHeight + (replaces_title ? TitleSpace : 0)));
    draw();
    // drawn last, so that a controller starts below it
    const ImVec2 after = ImGui::GetCursorPos();
    ImGui::PushClipRect(clip.Min, clip.Max, false);
    ImGui::SetCursorPos(ImVec2(start.x + controls, start.y + space));
    draw_controls();
    ImGui::SetCursorPos(ImVec2(start.x + width - button_width, start.y + space));
    const bool pressed = BackButton(button, ImVec2(button_width, ControlHeight));
    ImGui::PopClipRect();
    ImGui::SetCursorPos(ImVec2(after.x, after.y - ImGui::GetStyle().ItemSpacing.y));
    ImGui::Dummy(ImVec2(0, 0));
    return pressed;
}
}

// a title with a back button, and draw() below it. true if that button or b was pressed.
// draw_controls() can add more buttons on the left of it, after draw(). controls_width is for all of them together
template<typename F, typename G = Detail::NoControls> inline bool Page(const RowInfo& title, float width, F&& draw, const char* back = "Back",
                                                                     float controls_width = 0, G&& draw_controls = G())
{
    const float button_width = ImMax(96.0f, Detail::GetButtonWidth(back, Detail::GetKeyInfo(ImGuiKey_GamepadFaceDown).Icon));
    return Detail::Page(title, width, button_width, back, draw, controls_width, draw_controls);
}

// a row at the bottom of a window that doesn't scroll, for buttons or a hint. call it last
template<typename F> inline void Footer(F&& draw)
{
    static constexpr float space = 8; // on top of what is between all controls
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImVec2 start = ImGui::GetCursorPos();
    const float bottom = ImGui::GetCursorScreenPos().y + space + ControlHeight;
    ImGui::SetCursorPos(ImVec2(start.x, start.y + space));
    draw();
    window->DC.CursorMaxPos.y = bottom; // even if nothing is in it
    ImGui::SetCursorPos(start);         // or the next item would make the window higher
}

// one or two lines of small text. what comes next starts after width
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

// ImGui::Selectable() for long lists. a finger can scroll them without choosing a line.
// with ImGuiSelectableFlags_SelectOnNav, moving to a line with a controller already chooses it
inline bool Selectable(const char* label, bool selected = false, ImGuiSelectableFlags flags = 0, ImVec2 size = ImVec2(0, 0))
{
    const bool select_on_focus = flags & ImGuiSelectableFlags_SelectOnNav, is_dragging = Detail::IsDragging();
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableRounding, ImGui::GetStyle().FrameRounding);
    // half of it is added to the highlight on each side
    if (size.x == 0)
        ImGui::PushStyleVarX(ImGuiStyleVar_ItemSpacing, 16);
    // the chosen line should still look different while it's highlighted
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
    // a touch gives it the focus too, even if it's the start of a drag
    return pressed || (select_on_focus && ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible);
}
}
