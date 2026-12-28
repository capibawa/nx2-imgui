#pragma once
#include "style.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <string>

namespace Theme
{
// call it before text at the top of a window. letters start below the top of their line, so the space above them looks too large
inline void AlignFirstText() { ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 4); }

// ImGui::TextColored() with an ImU32
inline void TextColored(ImU32 color, const char* format, ...) IM_FMTARGS(2);
inline void TextColored(ImU32 color, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    ImGui::TextColoredV(ImGui::ColorConvertU32ToFloat4(color), format, args);
    va_end(args);
}

// wraps at width, or at the side of the window if it's 0. windows that fit their contents need a width,
// or a long text makes them wider
inline void TextWrapped(ImU32 color, float width, const char* format, ...) IM_FMTARGS(3);
inline void TextWrapped(ImU32 color, float width, const char* format, ...)
{
    if (width > 0)
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    va_list args;
    va_start(args, format);
    ImGui::TextWrappedV(format, args);
    va_end(args);
    ImGui::PopStyleColor();
    if (width > 0)
        ImGui::PopTextWrapPos();
}

// smaller text for explanations, with more lines if it's long
inline void SmallHint(const char* text, float width = 0, ImU32 color = DimColor)
{
    ImGui::PushFont(nullptr, SmallTextSize);
    TextWrapped(color, width, "%s", text);
    ImGui::PopFont();
}

// for a window that has nothing else to show, or an error. text is smaller and below name
inline void Message(const char* name, float width, const char* text = "", ImU32 color = TextColor)
{
    // keeps the window this wide, even if the text is short
    const ImVec2 pos = ImGui::GetCursorPos();
    ImGui::Dummy(ImVec2(width, 0));
    ImGui::SetCursorPos(pos);
    TextWrapped(color, width, "%s", name);
    if (*text == 0)
        return;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 6); // as close as in a list row
    SmallHint(text, width);
}

// ends at width, or at the right side of the window or column if it's 0
inline void TextRight(const char* text, float width = 0)
{
    const float space = width > 0 ? width : ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImMax(0.0f, space - ImGui::CalcTextSize(text).x));
    ImGui::TextUnformatted(text);
}

// the next item starts width from the start of the name
inline void Label(const char* name, float width)
{
    const float x = ImGui::GetCursorPosX();
    ImGui::TextUnformatted(name);
    ImGui::SameLine();
    ImGui::SetCursorPosX(x + width);
}

// in the middle of the space that is left in the window
inline void Placeholder(const char* text, ImU32 color = DimColor)
{
    const ImVec2 pos = ImGui::GetCursorPos(), space = ImGui::GetContentRegionAvail(), size = ImGui::CalcTextSize(text, nullptr, false, ImMax(space.x, 1.0f));
    ImGui::SetCursorPos(ImVec2(pos.x + ImFloor(ImMax(0.0f, space.x - size.x) / 2), pos.y + ImFloor(ImMax(0.0f, space.y - size.y) / 2)));
    TextWrapped(color, 0, "%s", text);
}

namespace Detail
{
// in imgui's current text color
inline void DrawText(ImVec2 pos, float width, const char* text, const char* end = nullptr)
{
    if (!end)
        end = text + strlen(text); // a value can have a ##
    if (width <= 0 || text == end)
        return;
    const ImVec2 max(pos.x + width, pos.y + 2 * ImGui::GetFontSize());
    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, max, max.x, text, end, nullptr);
}
}

// one line at a position on the screen. ends with "..." if it's longer than width
inline void DrawText(ImVec2 pos, float width, const char* text, ImU32 color = TextColor)
{
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    Detail::DrawText(pos, width, text);
    ImGui::PopStyleColor();
}

inline std::string GetSizeText(uint64_t size)
{
    char text[32];
    if (size < 1000)
        snprintf(text, sizeof(text), "%llu B", (unsigned long long)size);
    else if (size < 1000000)
        snprintf(text, sizeof(text), "%.1f KB", size / 1e3);
    else if (size < 1000000000)
        snprintf(text, sizeof(text), "%.1f MB", size / 1e6);
    else
        snprintf(text, sizeof(text), "%.2f GB", size / 1e9);
    return text;
}
}
