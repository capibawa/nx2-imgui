#include "list_search.h"
#include "accents.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "nx2-imgui/theme.h"
#include <string.h>

static void DrawMagnifier(ImVec2 center)
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddCircle(ImVec2(center.x - 2, center.y - 2), 6, Theme::DimColor, 0, 2);
    list->AddLine(ImVec2(center.x + 2, center.y + 2), ImVec2(center.x + 8, center.y + 8), Theme::DimColor, 2);
}

static void DrawCross(ImVec2 center)
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddLine(ImVec2(center.x - 5, center.y - 5), ImVec2(center.x + 5, center.y + 5), Theme::TextColor, 2);
    list->AddLine(ImVec2(center.x - 5, center.y + 5), ImVec2(center.x + 5, center.y - 5), Theme::TextColor, 2);
}

bool ListSearch_Draw(ListSearch& search, const char* hint, float width)
{
    ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImVec2 start = ImGui::GetCursorPos(), pos = ImGui::GetCursorScreenPos();
    const float text_width = search.Text[0] != 0 ? width - Theme::ControlHeight : width;
    bool was_cleared = false;
    // or the keyboard would stay open for the search of another page
    ImGui::PushID(hint);
    // a controller should start at the list
    ImGui::PushItemFlag(ImGuiItemFlags_NoNavDefaultFocus, true);
    // the cross is in the same frame
    ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + Theme::ControlHeight), ImGui::GetColorU32(ImGuiCol_FrameBg), ImGui::GetStyle().FrameRounding);
    const float center = pos.y + Theme::ControlHeight / 2 + Theme::Detail::LetterOffset;
    DrawMagnifier(ImVec2(pos.x + Theme::ControlHeight / 2, center));
    if (text_width != width)
    {
        ImGui::SetCursorPosX(start.x + text_width);
        ImGui::PushStyleColor(ImGuiCol_Button, 0);
        was_cleared = ImGui::Button("##clear", ImVec2(Theme::ControlHeight, Theme::ControlHeight));
        ImGui::PopStyleColor();
        DrawCross(ImVec2(pos.x + text_width + Theme::ControlHeight / 2, center));
        ImGui::SetCursorPos(start);
        if (was_cleared)
            search = {};
    }
    ImGui::SetNextItemWidth(text_width);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
    ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, Theme::ControlHeight);
    const bool has_changed = ImGui::InputTextWithHint("##Search", hint, search.Text, sizeof(search.Text)) || was_cleared;
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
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
    return has_changed || ImGui::IsItemDeactivated() || g.NavJustMovedToId == ImGui::GetItemID();
}

bool ListSearch_DrawFilter(ImGuiTextFilter& filter, const char* hint, float width)
{
    ListSearch search;
    ImStrncpy(search.Text, filter.InputBuf, sizeof(search.Text));
    ImGui::BeginGroup(); // or SameLine() continues before the cross
    ListSearch_Draw(search, hint, width);
    ImGui::EndGroup();
    if (strcmp(search.Text, filter.InputBuf) == 0)
        return false;
    ImStrncpy(filter.InputBuf, search.Text, sizeof(filter.InputBuf));
    filter.Build();
    return true;
}

void ListSearch_DrawNothing()
{
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Nothing found");
}

static unsigned int GetPlainLetter(unsigned int c)
{
    if (c == u'’')
        return '\'';
    if (c >= 0x250) // latin letters end here, and there are none of the others below
        return c;
    for (const auto& key : AccentKeys)
        for (const char16_t* accent = key.Accents; *accent != 0; accent++)
            if (*accent == c)
                return key.Letter;
    return c;
}

static std::string GetPlainText(const char* text)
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
        else if (c != u'™' && c != u'®')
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

bool ListSearch_Matches(const ListSearch& search, const std::string& name)
{
    return search.Text[0] == 0 || GetPlainText(name.c_str()).find(GetPlainText(search.Text)) != std::string::npos;
}
