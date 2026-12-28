#pragma once
#include "controls.h"
#include <string.h>

namespace Theme
{
// rows with a name on the left and what it's set to on the right. most are a single item, so a finger can tap all of it.
// only a slider has to be touched at its track, or a tap on its name would change it.
// after a row, its control is the last item, for functions like ImGui::IsItemDeactivatedAfterEdit()
class Settings
{
public:
    static constexpr float Height = ControlHeight + 8, TrackWidth = 224, MinTrackWidth = 96, NumberWidth = 64;

    explicit Settings(float width) : m_Width(width), m_Start(ImGui::GetCursorPos()) {}

    // the hint is a smaller text below the name
    template<typename T> bool Switch(const char* name, T* value, const char* hint = "")
    {
        const bool pressed = BeginSwitch(name, hint);
        if (pressed)
            *value = !*value;
        DrawSwitch(ImVec2(GetRight() - SwitchSize.x / 2, GetCenter()), *value);
        EndRow();
        return pressed;
    }

    // doesn't change it itself, for what can fail or is a flag. true if it was pressed
    bool Switch(const char* name, bool is_on, const char* hint = "")
    {
        const bool pressed = BeginSwitch(name, hint);
        DrawSwitch(ImVec2(GetRight() - SwitchSize.x / 2, GetCenter()), is_on);
        EndRow();
        return pressed;
    }

    // opens another page. if there is something to do on it, the value can have a color, with a dot before it
    bool Link(const char* name, const char* value = "", ImU32 color = 0)
    {
        const Item item = DrawItem(name);
        DrawChevron(ImVec2(GetRight() - 4, GetCenter() + Detail::LetterOffset), item.Highlighted);
        DrawNameAndValue(name, value, Detail::ArrowWidth, item.Highlighted, color);
        EndRow();
        return item.Pressed;
    }

    // nothing to press. if it was a link before, it keeps the highlight, or that would jump to another row
    void Text(const char* name, const char* value)
    {
        ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        DrawItem(name, g.NavId == ImGui::GetID(name) && g.NavCursorVisible ? Look_Highlighted : Look_Plain);
        ImGui::PopItemFlag();
        DrawNameAndValue(name, value, 0, false);
        EndRow();
    }

    // one of several. get_name returns that of an index, as a const char* or std::string
    template<typename F> bool Choice(const char* name, int* value, int count, F&& get_name)
    {
        const ImGuiID popup = ImHashStr("list", 0, ImGui::GetID(name));
        // the list has the highlight while it's open
        const Item item = DrawItem(name, ImGui::IsPopupOpen(popup, 0) ? Look_Open : Look_Plain);
        if (item.Pressed)
            ImGui::OpenPopupEx(popup);
        const bool changed = Detail::DrawChoices(popup, value, count, get_name, ImRect(m_Pos.x - RowPadding, m_Pos.y, GetRight() + RowPadding, m_Pos.y + m_Height), m_Width);
        Detail::DrawArrow(GetRight(), GetCenter(), item.Highlighted);
        DrawNameAndValue(name, Detail::AsText(get_name(*value)), Detail::ArrowWidth, item.Highlighted);
        EndRow();
        return changed;
    }

    template<size_t N> bool Choice(const char* name, int* value, const char* const (&names)[N])
    {
        return Choice(name, value, N, [&](int i) { return names[i]; });
    }

    bool Slider(const char* name, int* value, int min, int max, const char* format = "%d")
    {
        return FormattedSlider(name, value, min, max, format);
    }

    bool Slider(const char* name, float* value, float min, float max, const char* format = "%.3f")
    {
        return FormattedSlider(name, value, min, max, format);
    }

    // for a few steps whose texts don't follow a number format. get_text gets each of them in each picture, the longest can be in the middle
    template<typename F> std::enable_if_t<std::is_invocable_v<F&, int>, bool> Slider(const char* name, int* value, int min, int max, F&& get_text)
    {
        float width = 0;
        for (int i = min; i <= max; i++)
            width = ImMax(width, GetTextWidth(get_text(i)));
        return DrawSlider(name, value, min, max, get_text, width);
    }

    // one input of imgui. draw(id) has to use that id, and returns if the value changed
    template<typename F> bool Field(const char* name, float width, F&& draw)
    {
        BeginRow();
        const std::string label = std::string("##") + name;
        const ImGuiID id = ImGui::GetID(label.c_str());
        const ImRect box(m_Pos.x, m_Pos.y, GetRight() - width, m_Pos.y + Height);
        bool hovered;
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        const bool tapped = Detail::FlatButtonBehavior(ImHashStr("label", 0, id), box, 0, &hovered);
        ImGui::PopItemFlag();
        // the field isn't transparent, so the highlight below it can only know if that was hovered in the last picture
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        const bool highlighted = hovered || g.HoveredIdPreviousFrame == id || g.ActiveId == id || (g.NavId == id && g.NavCursorVisible);
        DrawBack(highlighted ? Look_Highlighted : Look_Plain, false);
        DrawName(name, box.GetWidth() - Gap);
        SetCursorToControl(width);
        ImGui::SetNextItemWidth(width);
        if (tapped)
            ImGui::SetKeyboardFocusHere();
        ImGui::PushStyleColor(ImGuiCol_NavCursor, 0);
        const bool changed = draw(label.c_str());
        ImGui::PopStyleColor();
        EndRow();
        return changed;
    }

    // for more than one thing to press, each with its own highlight. they need this width together,
    // and are next to each other with ImGui::SameLine()
    template<typename F> void Controls(const char* name, float width, F&& draw)
    {
        BeginRow();
        DrawBack(Look_Plain, false);
        DrawName(name, m_Width - width - Gap);
        SetCursorToControl(width);
        ImGui::PushID(name);
        ImGui::PushItemWidth(width);
        draw();
        ImGui::PopItemWidth();
        ImGui::PopID();
        EndRow();
    }

private:
    template<typename T> bool FormattedSlider(const char* name, T* value, T min, T max, const char* format)
    {
        char out[32];
        const auto text = [&](T number)
        {
            snprintf(out, sizeof(out), format, number);
            return out;
        };
        return DrawSlider(name, value, min, max, text, ImMax(GetTextWidth(text(min)), GetTextWidth(text(max))));
    }

    template<typename T> static float GetTextWidth(const T& text) { return ImGui::CalcTextSize(Detail::AsText(text)).x; }

    // the number is next to it, where the handle can't cover it. get_text gets the new value
    template<typename T, typename F> bool DrawSlider(const char* name, T* value, T min, T max, F&& get_text, float text_width)
    {
        BeginRow();
        // without enough space, first the track gets shorter, then the name is cut off
        const float right = GetRight() - ImMax(NumberWidth, text_width + Gap), name_end = m_Pos.x + GetNameWidth(name) + Gap;
        const float track = ImClamp(right - name_end, MinTrackWidth, TrackWidth), left = right - track, y = GetCenter();
        // imgui's own isn't visible, so it can come before the highlight below it
        ImGui::SetCursorScreenPos(ImVec2(left, y - ControlHeight / 2));
        ImGui::SetNextItemWidth(track);
        ImGui::PushID(name);
        bool highlighted;
        const bool changed = Detail::SliderTrack("##slider", value, min, max, [&](bool active, bool held)
        {
            highlighted = active;
            DrawBack(active ? Look_Highlighted : Look_Plain, held);
        });
        ImGui::PopID();
        DrawName(name, left - Gap - m_Pos.x);
        const auto& text = get_text(*value);
        const float width = ImMin(GetRight() - right, GetTextWidth(text));
        DrawText(ImVec2(GetRight() - width, GetTextY()), width, Detail::AsText(text), highlighted ? TextColor : DimColor);
        EndRow();
        return changed;
    }

    enum Look
    {
        Look_Plain,
        Look_Highlighted,
        Look_Open, // what it opened has the highlight
    };
    struct Item
    {
        bool Pressed, Highlighted;
    };

    float GetRight() const { return m_Pos.x + m_Width; }
    float GetCenter() const { return m_Pos.y + m_Height / 2; }
    float GetTextY() const { return GetCenter() - ImGui::GetFontSize() / 2; }
    void SetCursorToControl(float width) const { ImGui::SetCursorScreenPos(ImVec2(GetRight() - width, GetCenter() - ControlHeight / 2)); }

    void BeginRow(float height = Height)
    {
        m_Height = height;
        ImGui::SetCursorPos(m_Start);
        m_Pos = ImGui::GetCursorScreenPos();
    }

    void EndRow()
    {
        ImGuiContext& g = *ImGui::GetCurrentContext();
        const ImGuiLastItemData item = g.LastItemData;
        m_Start.y += m_Height;
        ImGui::SetCursorPos(m_Start);
        // a slider draws its number past the end of its item. and what comes after all rows gets the usual space, or it would touch the highlight
        ImGui::Dummy(ImVec2(m_Width, 0));
        g.LastItemData = item;
    }

    // a line would touch the highlight of the row above or below it
    void DrawBack(Look look, bool held)
    {
        const float line = 2 * GetPixelSize();
        const ImRect box(m_Pos.x - RowPadding, m_Pos.y - line / 2, GetRight() + RowPadding, m_Pos.y + m_Height + line / 2);
        if (look == Look_Highlighted)
            Detail::DrawFocus(ImGui::GetWindowDrawList(), box, held);
        else if (look == Look_Open)
            ImGui::GetWindowDrawList()->AddRectFilled(box.Min, box.Max, HighlightColor, ControlRadius);
        else if (m_HasLine)
            DrawLine(m_Pos, m_Width);
        m_HasLine = look == Look_Plain;
    }

    Item DrawItem(const char* name, Look look = Look_Plain, float height = Height)
    {
        BeginRow(height);
        Item item;
        item.Pressed = Detail::FlatButtonBehavior(ImGui::GetID(name), ImRect(m_Pos.x, m_Pos.y, GetRight(), m_Pos.y + m_Height), 0, &item.Highlighted);
        if (item.Highlighted && look == Look_Plain)
            look = Look_Highlighted;
        item.Highlighted = look != Look_Plain;
        DrawBack(look, ImGui::IsItemActive());
        return item;
    }

    void DrawName(const char* name, float width) const
    {
        Detail::DrawText(ImVec2(m_Pos.x, GetTextY()), width, name, ImGui::FindRenderedTextEnd(name));
    }

    bool BeginSwitch(const char* name, const char* hint)
    {
        const Item item = DrawItem(name, Look_Plain, *hint ? RowHeight : Height);
        const float width = m_Width - SwitchSize.x - Gap;
        if (*hint)
        {
            Detail::DrawText(ImVec2(m_Pos.x, m_Pos.y + 9), width, name, ImGui::FindRenderedTextEnd(name));
            ImGui::PushFont(nullptr, SmallTextSize);
            DrawText(ImVec2(m_Pos.x, m_Pos.y + 33), width, hint, DimColor);
            ImGui::PopFont();
        }
        else
            DrawName(name, width);
        return item.Pressed;
    }

    static float GetNameWidth(const char* name) { return ImGui::CalcTextSize(name, nullptr, true).x; }

    // split the row evenly only if both texts are long
    void DrawNameAndValue(const char* name, const char* text, float space, bool highlighted, ImU32 color = 0) const
    {
        const float dot = color != 0 ? 16 : 0;
        const float available = m_Width - space - dot - 2 * Gap;
        const float width = ImMin(ImGui::CalcTextSize(text).x, available - ImMin(GetNameWidth(name), available / 2));
        const float x = GetRight() - space - width;
        DrawName(name, *text || color ? available - width : m_Width - space);
        if (color != 0)
            DrawStatusDot(ImVec2(x - dot, GetCenter() + Detail::LetterOffset), color);
        DrawText(ImVec2(x, GetTextY()), width, text, color != 0 ? color : highlighted ? TextColor : DimColor);
    }

    float  m_Width, m_Height = Height; // of the row
    ImVec2 m_Start, m_Pos; // of it, in the window and on the screen
    bool   m_HasLine = false; // above the next row
};
}
