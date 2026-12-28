#pragma once
#include "style.h"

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
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, window == ImGui::GetCurrentContext()->NavWindow ? DimColor : OutlineColor);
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
    ImGui::PopClipRect();
    ImGuiWindow* area = ImGui::GetCurrentWindow();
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
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().WindowPadding.x, (ControlHeight - TitleTextSize) / 2));
    PushScrollbarColor(ImGui::FindWindowByName(title));
    flags |= ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;
    const bool is_shown = flags & ImGuiWindowFlags_Modal ? ImGui::BeginPopupModal(title, open, flags) : ImGui::Begin(title, open, flags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopFont();
    return is_shown;
}

// a footer goes up to the sides and would cover imgui's own border
inline void DrawWindowOutline()
{
    const ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImRect box = window->Rect();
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
