#pragma once
#include "style.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <string>

namespace Theme
{
// letters start a bit below the top of their line. without this, the space above them looks larger than the one at the bottom
inline void AlignFirstText() { ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 4); }

// like ImGui::TextColored(), but with a color from here
inline void TextColored(ImU32 color, const char* format, ...) IM_FMTARGS(2);
inline void TextColored(ImU32 color, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    ImGui::TextColoredV(ImGui::ColorConvertU32ToFloat4(color), format, args);
    va_end(args);
}

// the same with more lines, if it's longer than width. 0 is up to the right side of the window. a window that is as large
// as what is in it needs a width, or a long text makes it wider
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

// an explanation. long ones get more lines
inline void SmallHint(const char* text, float width = 0, ImU32 color = DimColor)
{
    ImGui::PushFont(nullptr, SmallTextSize);
    TextWrapped(color, width, "%s", text);
    ImGui::PopFont();
}

// in place of what the window would show, or an error. the text below it is smaller, and both get more lines if they're longer than width
inline void Message(const char* name, float width, const char* text = "", ImU32 color = TextColor)
{
    // the window is that wide, also with a short text
    const ImVec2 pos = ImGui::GetCursorPos();
    ImGui::Dummy(ImVec2(width, 0));
    ImGui::SetCursorPos(pos);
    TextWrapped(color, width, "%s", name);
    if (*text == 0)
        return;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 6); // as close as in a row
    SmallHint(text, width);
}

// ends width from here, for numbers below each other. 0 is the right side of the window or column
inline void TextRight(const char* text, float width = 0)
{
    const float space = width > 0 ? width : ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImMax(0.0f, space - ImGui::CalcTextSize(text).x));
    ImGui::TextUnformatted(text);
}

// a name. what comes next is its value, and starts width from here
inline void Label(const char* name, float width)
{
    const float x = ImGui::GetCursorPosX();
    ImGui::TextUnformatted(name);
    ImGui::SameLine();
    ImGui::SetCursorPosX(x + width);
}

// in the middle of what is left of the window, if there is nothing else to show there
inline void Placeholder(const char* text, ImU32 color = DimColor)
{
    const ImVec2 pos = ImGui::GetCursorPos(), space = ImGui::GetContentRegionAvail(), size = ImGui::CalcTextSize(text, nullptr, false, ImMax(space.x, 1.0f));
    ImGui::SetCursorPos(ImVec2(pos.x + ImFloor(ImMax(0.0f, space.x - size.x) / 2), pos.y + ImFloor(ImMax(0.0f, space.y - size.y) / 2)));
    TextWrapped(color, 0, "%s", text);
}

namespace Detail
{
// up to end, in imgui's current color
inline void DrawText(ImVec2 pos, float width, const char* text, const char* end = nullptr)
{
    if (!end)
        end = text + strlen(text); // preserve literal ## in values
    if (width <= 0 || text == end)
        return;
    const ImVec2 max(pos.x + width, pos.y + 2 * ImGui::GetFontSize());
    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, max, max.x, text, end, nullptr);
}
}

// one line at a position on the screen. if it's longer than width, it ends with "..."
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
