#pragma once
#include "style.h"

namespace Theme
{
// call it after an item, then a finger can scroll its window by it. imgui itself only has the scrollbar.
// what is in here does that already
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

// only its highlight is visible, draw the rest on top of it. inset makes that smaller than what can be touched, or larger if it's negative
inline bool FlatButton(const char* label, ImVec2 size, ImVec2 inset = ImVec2(0, 0), bool* highlighted = nullptr)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImRect box(pos, ImVec2(pos.x + size.x, pos.y + size.y));
    bool has_highlight;
    const bool pressed = Detail::FlatButtonBehavior(ImGui::GetID(label), box, 0, &has_highlight);
    if (has_highlight)
    {
        box.Expand(ImVec2(-inset.x, -inset.y));
        Detail::DrawFocus(ImGui::GetWindowDrawList(), box, ImGui::IsItemActive());
    }
    if (highlighted != nullptr)
        *highlighted = has_highlight;
    return pressed;
}

namespace Detail
{
struct KeyInfo { ImGuiKey Key; ImWchar Icon; const char* Name; };
// in the console's fonts
inline constexpr KeyInfo Keys[] =
{
    { ImGuiKey_GamepadFaceRight, 0xE0E0, "A" },
    { ImGuiKey_GamepadFaceDown,  0xE0E1, "B" },
    { ImGuiKey_GamepadFaceUp,    0xE0E2, "X" },
    { ImGuiKey_GamepadFaceLeft,  0xE0E3, "Y" },
    { ImGuiKey_GamepadL1,        0xE0E4, "L" },
    { ImGuiKey_GamepadR1,        0xE0E5, "R" },
    { ImGuiKey_GamepadL2,        0xE0E6, "ZL" },
    { ImGuiKey_GamepadR2,        0xE0E7, "ZR" },
    { ImGuiKey_GamepadDpadUp,    0xE0EB, "Up" },
    { ImGuiKey_GamepadDpadDown,  0xE0EC, "Down" },
    { ImGuiKey_GamepadDpadLeft,  0xE0ED, "Left" },
    { ImGuiKey_GamepadDpadRight, 0xE0EE, "Right" },
    { ImGuiKey_GamepadStart,     0xE0EF, "+" },
    { ImGuiKey_GamepadBack,      0xE0F0, "-" },
};

inline KeyInfo GetKeyInfo(ImGuiKey key)
{
    for (const KeyInfo& info : Keys)
        if (info.Key == key)
            return info;
    return { key, 0, ImGui::GetKeyName(key) };
}

// false if there's only imgui's font
inline bool HasButtonIcon(ImWchar icon) { return icon != 0 && ImGui::GetFont()->IsGlyphInFont(icon); }

inline void DrawButtonIcon(ImDrawList* list, ImVec2 center, ImWchar icon, ImU32 color)
{
    // not as text, those fonts have another baseline than imgui's
    const ImFontGlyph* glyph = ImGui::GetFontBaked()->FindGlyph(icon);
    const float pixel = GetPixelSize(), width = glyph->X1 - glyph->X0, height = glyph->Y1 - glyph->Y0;
    const ImVec2 pos(ImFloor((center.x - width / 2) / pixel) * pixel, ImFloor((center.y - height / 2) / pixel) * pixel);
    list->AddImage(ImGui::GetIO().Fonts->TexRef, pos, ImVec2(pos.x + width, pos.y + height), ImVec2(glyph->U0, glyph->V0), ImVec2(glyph->U1, glyph->V1), color);
}

inline void ButtonIcon(ImWchar icon, const char* name)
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
}

// the icon of a button of the controller, in a line of dim text. its name if there's only imgui's font
inline void KeyIcon(ImGuiKey key)
{
    const Detail::KeyInfo info = Detail::GetKeyInfo(key);
    Detail::ButtonIcon(info.Icon, info.Name);
}

// next to text that has the same center. nothing if there's only imgui's font
inline void DrawKeyIcon(ImVec2 center, ImGuiKey key, ImU32 color = DimColor)
{
    if (const ImWchar icon = Detail::GetKeyInfo(key).Icon; Detail::HasButtonIcon(icon))
        Detail::DrawButtonIcon(ImGui::GetWindowDrawList(), ImVec2(center.x, center.y + 2), icon, ImGui::GetColorU32(color)); // letters are a bit below the middle
}

namespace Detail
{
inline float GetButtonWidth(const char* label, ImWchar icon)
{
    static constexpr float space = 6;
    return ImGui::CalcTextSize(label, nullptr, true).x + 2 * ImGui::GetStyle().FramePadding.x + (HasButtonIcon(icon) ? ImGui::GetFontSize() + space : 0);
}

inline bool Button(const char* label, ImVec2 size, ImWchar icon = 0, ImU32 icon_color = DimColor)
{
    const ImGuiWindow* window = ImGui::GetCurrentWindow();
    const bool can_scroll = window->ScrollMax.y > 0 || ((window->Flags & ImGuiWindowFlags_ChildWindow) && window->ParentWindow->ScrollMax.y > 0);
    const bool is_dragging = can_scroll && IsDragging(), has_icon = HasButtonIcon(icon);
    if (is_dragging)
        for (const ImGuiCol color : { ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive })
            ImGui::PushStyleColor(color, ImGui::GetStyleColorVec4(ImGuiCol_Button));
    // the text moves to the right, so that both together are in the middle
    const float icon_width = GetButtonWidth(label, icon) - GetButtonWidth(label, 0);
    if (has_icon)
    {
        size.x = ImGui::CalcItemSize(size, GetButtonWidth(label, icon), 0).x;
        ImGui::PushStyleVarX(ImGuiStyleVar_ButtonTextAlign, 0.5f + icon_width / 2 / ImMax(size.x - GetButtonWidth(label, 0), icon_width));
    }
    const bool pressed = ImGui::Button(label, size);
    if (has_icon)
        ImGui::PopStyleVar();
    if (is_dragging)
        ImGui::PopStyleColor(2);
    if (can_scroll)
        DragList();
    if (has_icon)
    {
        const ImVec2 center = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter();
        const float text_width = ImGui::CalcTextSize(label, nullptr, true).x, space = icon_width - ImGui::GetFontSize();
        DrawButtonIcon(ImGui::GetWindowDrawList(), ImVec2(center.x - (text_width + space) / 2, center.y + 2), icon, ImGui::GetColorU32(icon_color)); // letters are a bit below the middle
    }
    return pressed && !(can_scroll && WasDragged());
}

inline bool MainButton(const char* label, ImVec2 size, ImWchar icon = 0)
{
    static constexpr ImU32 icon_color = IM_COL32(225, 235, 250, 255); // the usual one is hard to see on blue
    ImGui::PushStyleColor(ImGuiCol_Button, MainColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, MainHoveredColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, MainActiveColor);
    const bool pressed = Button(label, size, icon, icon_color);
    ImGui::PopStyleColor(3);
    return pressed;
}
}

// ---- buttons. like with ImGui::Button(), a size of 0 is that of the text, and a negative one goes up to the side of the window.
// in a list, a finger can scroll by them, and then they aren't pressed

inline bool Button(const char* label, ImVec2 size = ImVec2(0, 0)) { return Detail::Button(label, size); }

// for what one most likely wants to do
inline bool MainButton(const char* label, ImVec2 size = ImVec2(0, 0)) { return Detail::MainButton(label, size); }

// for what can lose something
inline bool DangerButton(const char* label, ImVec2 size = ImVec2(0, 0))
{
    static constexpr Detail::StyleColor colors[] =
    {
        { ImGuiCol_Button, IM_COL32(92, 40, 40, 255) },
        { ImGuiCol_ButtonHovered, IM_COL32(150, 52, 48, 255) },
        { ImGuiCol_ButtonActive, IM_COL32(120, 40, 38, 255) },
        { ImGuiCol_Text, IM_COL32(255, 200, 190, 255) },
    };
    for (const auto& entry : colors)
        ImGui::PushStyleColor(entry.Id, entry.Color);
    const bool pressed = Detail::Button(label, size);
    ImGui::PopStyleColor(IM_COUNTOF(colors));
    return pressed;
}

// the key presses it too, and it shows the icon of that key. flags like ImGuiInputFlags_Repeat
inline bool ShortcutButton(const char* label, ImGuiKey key, ImVec2 size = ImVec2(0, 0), ImGuiInputFlags flags = 0)
{
    ImGui::SetNextItemShortcut(key, flags);
    return Detail::Button(label, size, Detail::GetKeyInfo(key).Icon);
}

inline bool MainShortcutButton(const char* label, ImGuiKey key, ImVec2 size = ImVec2(0, 0), ImGuiInputFlags flags = 0)
{
    ImGui::SetNextItemShortcut(key, flags);
    return Detail::MainButton(label, size, Detail::GetKeyInfo(key).Icon);
}

// only shows the icon, for a key that already does the same
inline bool IconButton(const char* label, ImGuiKey key, ImVec2 size = ImVec2(0, 0)) { return Detail::Button(label, size, Detail::GetKeyInfo(key).Icon); }

// b does the same
inline bool BackButton(const char* label = "Back", ImVec2 size = ImVec2(0, 0))
{
    const bool pressed = IconButton(label, ImGuiKey_GamepadFaceDown, size);
    return pressed || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false);
}
}
