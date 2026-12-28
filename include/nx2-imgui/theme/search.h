#pragma once
#include "accents.h"
#include "text.h"

namespace Theme
{
// a list with more rows gets a search
inline constexpr size_t SearchedRows = 10;

namespace Detail
{
inline unsigned int GetPlainLetter(unsigned int c)
{
    if (c == u'\u2019') // the ' that some names have
        return '\'';
    if (c >= 0x250) // latin letters end here, and there are none of the others below
        return c;
    for (const auto& key : AccentKeys)
        for (const char16_t* accent = key.Accents; *accent != 0; accent++)
            if (*accent == c)
                return key.Letter;
    return c;
}

inline std::string GetPlainText(const char* text)
{
    std::string plain;
    // a letter can be cut off, or in another encoding
    const char* const end = text + strlen(text);
    while (text < end)
    {
        unsigned int c;
        text += ImTextCharFromUtf8(&c, text, end);
        if (c < 0x80)
            plain += (char)c;
        else if (c != u'\u2122' && c != u'\u00AE') // the signs for trademarks
        {
            char letter[5];
            ImTextCharToUtf8(letter, GetPlainLetter(c));
            plain += letter;
        }
    }
    for (char& c : plain)
        c = ImToUpper(c);
    return plain;
}

inline void DrawMagnifier(ImVec2 center)
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddCircle(ImVec2(center.x - 2, center.y - 2), 6, DimColor, 0, 2);
    list->AddLine(ImVec2(center.x + 2, center.y + 2), ImVec2(center.x + 8, center.y + 8), DimColor, 2);
}

inline void DrawCross(ImVec2 center)
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddLine(ImVec2(center.x - 5, center.y - 5), ImVec2(center.x + 5, center.y + 5), TextColor, 2);
    list->AddLine(ImVec2(center.x - 5, center.y + 5), ImVec2(center.x + 5, center.y - 5), TextColor, 2);
}

inline bool SearchField(const char* hint, char* text, size_t size, float width)
{
    const ImGuiContext& g = *ImGui::GetCurrentContext(); // imgui's name for the key of a needs it
    const ImVec2 start = ImGui::GetCursorPos(), pos = ImGui::GetCursorScreenPos();
    const float text_width = *text != 0 ? width - ControlHeight : width, center = pos.y + ControlHeight / 2 + LetterOffset;
    bool was_cleared = false;
    // or the keyboard would stay open for the search of another page
    ImGui::PushID(hint);
    // a controller should start at the list
    ImGui::PushItemFlag(ImGuiItemFlags_NoNavDefaultFocus, true);
    // the cross is in the same frame
    ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + ControlHeight), ImGui::GetColorU32(ImGuiCol_FrameBg), ImGui::GetStyle().FrameRounding);
    DrawMagnifier(ImVec2(pos.x + ControlHeight / 2, center));
    if (text_width != width)
    {
        ImGui::SetCursorPosX(start.x + text_width);
        ImGui::PushStyleColor(ImGuiCol_Button, 0);
        was_cleared = ImGui::Button("##clear", ImVec2(ControlHeight, ControlHeight));
        ImGui::PopStyleColor();
        DrawCross(ImVec2(pos.x + text_width + ControlHeight / 2, center));
        ImGui::SetCursorPos(start);
        if (was_cleared)
            *text = 0;
    }
    ImGui::SetNextItemWidth(text_width);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
    ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, ControlHeight);
    const bool has_changed = ImGui::InputTextWithHint("##Search", hint, text, size) || was_cleared;
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::GetCurrentWindow()->DC.CursorPosPrevLine.x = pos.x + width; // or ImGui::SameLine() continues before the cross
    if (has_changed)
        ImGui::SetNextWindowScroll(ImVec2(0, 0));
    // the cross is gone now. a long press of a on the field would open the keyboard, so not with this one
    if (was_cleared)
    {
        ImGui::FocusItem();
        ImGui::SetKeyOwner(ImGuiKey_NavGamepadActivate, ImGui::GetItemID(), ImGuiInputFlags_LockUntilRelease);
    }
    ImGui::PopItemFlag();
    ImGui::PopID();
    return has_changed;
}
}

// what is typed into a SearchField()
struct Search
{
    char Text[64] = "";

    // what the keyboard can't type, or only slowly, doesn't matter: large letters, accents, and the signs for trademarks
    bool Matches(const char* name) const
    {
        return Text[0] == 0 || Detail::GetPlainText(name).find(Detail::GetPlainText(Text)) != std::string::npos;
    }
};

// with a cross to clear it. true if the text changed. call it right before the list, which goes to its top then
inline bool SearchField(const char* hint, Search* search, float width) { return Detail::SearchField(hint, search->Text, sizeof(search->Text), width); }

// for imgui's filter, which also takes "a,b" and "-c"
inline bool SearchField(const char* hint, ImGuiTextFilter* filter, float width)
{
    const bool has_changed = Detail::SearchField(hint, filter->InputBuf, sizeof(filter->InputBuf), width);
    if (has_changed)
        filter->Build();
    return has_changed;
}
}
