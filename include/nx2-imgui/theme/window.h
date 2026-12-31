#pragma once
#include "style.h"
#include <initializer_list>

namespace Theme
{
// call it after an item, so that a finger can scroll the window from there. imgui only has the scrollbar.
// the controls in Theme do it already
inline void DragList()
{
    if (!ImGui::IsItemActive() || !ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        return;
    ImGuiWindow* list = ImGui::GetCurrentWindow();
    const float wanted = list->Scroll.y - ImGui::GetIO().MouseDelta.y, y = ImClamp(wanted, 0.0f, list->ScrollMax.y);
    ImGui::SetScrollY(list, y);
    // at the end, scrolls the window around it. not for popups, as their parent is only behind them
    if (list->Flags & ImGuiWindowFlags_ChildWindow)
        ImGui::SetScrollY(list->ParentWindow, list->ParentWindow->Scroll.y + wanted - y);
}

// call it last in a window, so that a finger can also scroll from text and empty space
inline void DragWindow()
{
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    // if there's nothing to scroll, imgui moves the window as usual
    if (window->SkipItems || (window->ScrollMax.y <= 0 && !window->ScrollbarX))
        return;
    const ImGuiID id = window->GetID("drag window");
    bool hovered, held;
    ImGui::ItemAdd(window->InnerRect, id, nullptr, ImGuiItemFlags_NoNav);
    ImGui::ButtonBehavior(window->InnerRect, id, &hovered, &held, ImGuiButtonFlags_NoNavFocus);
    DragList();
    if (window->ScrollbarX && held && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        ImGui::SetScrollX(window, ImClamp(window->Scroll.x - ImGui::GetIO().MouseDelta.x, 0.0f, window->ScrollMax.x));
}

// true if the finger that let go of an item was scrolling, and didn't tap it
inline bool WasDragged()
{
    const ImGuiIO& io = ImGui::GetIO();
    return ImGui::IsMouseReleased(ImGuiMouseButton_Left) && io.MouseDragMaxDistanceSqr[0] >= io.MouseDragThreshold * io.MouseDragThreshold;
}

namespace Detail
{
// if two are next to each other, the one that the controller scrolls is lighter
inline void PushScrollbarColor(const ImGuiWindow* window)
{
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, window == ImGui::GetCurrentContext()->NavWindow ? DimColor : OffColor);
}

// a soft shadow around a box, a bit lower than the box itself. the part that the box covers is left out, because the cpu would
// need long to draw it. that's why it can also be drawn after the box
inline void DrawShadow(ImDrawList* list, const ImRect& box, float rounding, float strength = 0.3f)
{
    static constexpr float size = 18, offset = 5;
    static constexpr int steps = 4, corner_points = 9, points = 4 * corner_points; // more steps look rounder
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    list->PushClipRectFullScreen();
    list->PrimReserve(points * (steps - 1) * 6, points * steps);
    const unsigned int first = list->_VtxCurrentIdx;
    for (int step = 0; step < steps; step++)
    {
        const float t = (float)step / (steps - 1), radius = rounding + size * t;
        const ImU32 color = IM_COL32(0, 0, 0, (int)(strength * (1 - t) * (1 - t) * 255 + 0.5f));
        for (int i = 0; i < points; i++)
        {
            // clockwise, from the left end of the top left corner
            const int corner = i / corner_points;
            const float angle = IM_PI * (1 + (corner + (float)(i % corner_points) / (corner_points - 1)) / 2);
            const ImVec2 center(corner == 0 || corner == 3 ? box.Min.x + rounding : box.Max.x - rounding, corner < 2 ? box.Min.y + rounding : box.Max.y - rounding);
            list->PrimWriteVtx(ImVec2(center.x + ImCos(angle) * radius, center.y + ImSin(angle) * radius + offset * t), uv, color);
        }
    }
    for (int step = 0; step < steps - 1; step++)
        for (int i = 0; i < points; i++)
        {
            const unsigned int a = first + step * points + i, b = first + step * points + (i + 1) % points;
            for (const unsigned int idx : { a, b, b + points, a, b + points, a + points })
                list->PrimWriteIdx((ImDrawIdx)idx);
        }
    list->PopClipRect();
}

// for dropdown lists and other popups. they open on top of a menu, and a light menu would look dirty with the usual shadow
inline void DrawPopupShadow()
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImRect box = ImGui::GetCurrentWindow()->Rect();
    const float rounding = ImGui::GetStyle().PopupRounding, pixel = GetPixelSize();
    // it starts below the outline, or its smooth corners would have gaps
    ImRect inner = box;
    inner.Expand(-pixel);
    DrawShadow(list, inner, rounding - pixel, g_WantsLight ? 0.16f : 0.3f);
    list->PushClipRect(box.Min, box.Max);
    list->AddRect(box.Min, box.Max, EdgeColor, rounding, 2 * pixel);
    list->PopClipRect();
}

inline ImU32 GetBackColor(const ImGuiWindow* area)
{
    const ImGuiWindow* behind = area->ParentWindow;
    return ImGui::GetColorU32(behind->ChildFlags & ImGuiChildFlags_FrameStyle ? ImGuiCol_FrameBg : behind->Flags & ImGuiWindowFlags_Popup ? ImGuiCol_PopupBg : ImGuiCol_WindowBg);
}

// lets the rows at the top or bottom fade out if there are more behind them. never over the highlight, which has to stay readable
inline void DrawFades(const ImGuiWindow* area)
{
    static constexpr float height = 14, space = 8; // the letters of a half row stay readable. space is what the highlight can need around its row
    const ImRect inner = area->InnerRect;
    float above = ImMin(area->Scroll.y * 2, height), below = ImMin((area->ScrollMax.y - area->Scroll.y) * 2, height);
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (g.NavWindow == area && g.NavCursorVisible)
    {
        const ImRect focused = ImGui::WindowRectRelToAbs(g.NavWindow, area->NavRectRel[ImGuiNavLayer_Main]);
        if (focused.Min.y - space < inner.Min.y + above && focused.Max.y > inner.Min.y)
            above = 0;
        if (focused.Max.y + space > inner.Max.y - below && focused.Min.y < inner.Max.y)
            below = 0;
    }
    const float left = inner.Min.x - RowPadding;
    const ImU32 color = GetBackColor(area), clear = color & ~IM_COL32_A_MASK;
    if (above > 0)
        area->DrawList->AddRectFilledMultiColor(ImVec2(left, inner.Min.y), ImVec2(inner.Max.x, inner.Min.y + above), color, color, clear, clear);
    if (below > 0)
        area->DrawList->AddRectFilledMultiColor(ImVec2(left, inner.Max.y - below), inner.Max, clear, clear, color, color);
}
}

// ImGui::BeginChild() with the scrollbar next to it, in the padding of the window. a finger can scroll from anywhere in it,
// and highlights can be wider than it by RowPadding. always call EndScrollArea()
inline void BeginScrollArea(const char* name, ImVec2 size)
{
    ImGui::BeginChild(name, size, ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollbar);
    const ImRect clip = ImGui::GetCurrentWindow()->ClipRect;
    ImGui::PushClipRect(ImVec2(clip.Min.x - RowPadding, clip.Min.y), ImVec2(clip.Max.x + RowPadding, clip.Max.y), false);
}

inline void EndScrollArea()
{
    ImGuiWindow* area = ImGui::GetCurrentWindow();
    if (ImGui::IsRectVisible(area->InnerRect.Min, area->InnerRect.Max))
        Detail::DrawFades(area);
    ImGui::PopClipRect();
    if (area->ScrollMax.y > 0)
    {
        const ImRect inner = area->InnerRect, bar(inner.Max.x, inner.Min.y, inner.Max.x + ImGui::GetStyle().ScrollbarSize, inner.Max.y);
        const float end = ImMin(bar.Max.x, area->ParentWindow->InnerRect.Max.x);
        // or a finger on the scrollbar would touch the window around it. imgui adds the touch padding again
        area->OuterRectClipped.Max.x = end - ImGui::GetStyle().TouchExtraPadding.x;
        ImGui::PushClipRect(ImVec2(bar.Min.x, area->OuterRectClipped.Min.y), ImVec2(end, area->OuterRectClipped.Max.y), false);
        Detail::PushScrollbarColor(area);
        ImS64 scroll = (ImS64)area->Scroll.y;
        const ImS64 visible = (ImS64)inner.GetHeight();
        if (ImGui::ScrollbarEx(bar, ImGui::GetWindowScrollbarID(area, ImGuiAxis_Y), ImGuiAxis_Y, &scroll, visible, visible + (ImS64)area->ScrollMax.y))
            ImGui::SetScrollY((float)scroll);
        ImGui::PopStyleColor();
        ImGui::PopClipRect();
    }
    DragWindow();
    ImGui::EndChild();
}

namespace Detail
{
// aligns the title with the content
inline bool BeginWindow(const char* title, bool* open, ImGuiWindowFlags flags)
{
    if (!(ImGui::GetCurrentContext()->NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasSize))
        flags |= ImGuiWindowFlags_AlwaysAutoResize;
    ImGui::PushFont(nullptr, TitleTextSize);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().WindowPadding.x, (TitleHeight - TitleTextSize) / 2));
    PushScrollbarColor(ImGui::FindWindowByName(title));
    flags |= ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;
    const bool is_shown = flags & ImGuiWindowFlags_Modal ? ImGui::BeginPopupModal(title, open, flags) : ImGui::Begin(title, open, flags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopFont();
    // the title doesn't look like a bar, so what follows can be closer to it
    if (is_shown && !(flags & ImGuiWindowFlags_NoTitleBar))
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - ImGui::GetStyle().WindowPadding.y + TitleSpace);
    return is_shown;
}

// the outline of a window and its shadow. drawn last, or contents that go up to the sides would cover the outline
inline void DrawWindowOutline()
{
    const ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImRect box = window->Rect();
    DrawShadow(window->DrawList, box, window->WindowRounding);
    window->DrawList->PushClipRect(box.Min, box.Max);
    window->DrawList->AddRect(box.Min, box.Max, EdgeColor, window->WindowRounding, 2 * GetPixelSize());
    window->DrawList->PopClipRect();
}

inline void EndWindow()
{
    DrawWindowOutline();
    ImGui::End();
}
}

// ImGui::Begin() with the theme. fits its contents unless you call ImGui::SetNextWindowSize().
// always call EndWindow(), even if this returns false
inline bool BeginWindow(const char* title, bool* open = nullptr, ImGuiWindowFlags flags = 0)
{
    Push();
    return Detail::BeginWindow(title, open, flags);
}

inline void EndWindow()
{
    DragWindow();
    Detail::EndWindow();
    Pop();
}

// a window in the middle of the screen that blocks everything behind it. open it with ImGui::OpenPopup(title), and close it
// with ImGui::CloseCurrentPopup(). b only works with BackButton() or IsBackPressed() in it. only call EndDialog() if this returned true
inline bool BeginDialog(const char* title, ImGuiWindowFlags flags = 0)
{
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), 0, ImVec2(0.5f, 0.5f));
    Push();
    if (!Detail::BeginWindow(title, nullptr, flags | ImGuiWindowFlags_Modal | ImGuiWindowFlags_NoMove))
    {
        Pop();
        return false;
    }
    // imgui's default makes the background lighter. it's drawn after all windows, when a pushed color is already gone
    ImGui::GetStyle().Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.6f);
    return true;
}

inline void EndDialog()
{
    DragWindow();
    Detail::DrawWindowOutline();
    ImGui::EndPopup();
    Pop();
}

// for what stays on screen during a game. x and y go from 0 at the left or top to 1 at the right or bottom.
// it takes no input and stays behind the menu. always call EndHud()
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

inline void EndHud() { ImGui::End(); }
}
