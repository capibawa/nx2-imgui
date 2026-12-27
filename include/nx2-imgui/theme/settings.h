#pragma once
#include "controls.h"

namespace Theme
{
// rows with a name on the left and what it's set to on the right. most are a single item, so a finger can tap all of it.
// only a slider has to be touched at its track, or a tap on its name would change it
class Settings
{
public:
    static constexpr float Height = ControlHeight + 8, TrackWidth = 224, MinTrackWidth = 96, NumberWidth = 64;

    explicit Settings(float width) : m_Width(width), m_Start(ImGui::GetCursorPos()) {}

    template<typename T> bool Switch(const char* name, T* value)
    {
        const bool pressed = DrawItem(name).Pressed;
        if (pressed)
            *value = !*value;
        DrawSwitch(ImVec2(GetRight() - SwitchSize.x / 2, GetCenter()), *value);
        EndRow();
        return pressed;
    }

    // opens another page. gets_focus is for the way back
    bool Link(const char* name, const char* value, bool gets_focus = false)
    {
        const Item item = DrawItem(name);
        if (gets_focus)
            ImGui::FocusItem();
        DrawChevron(ImVec2(GetRight() - 4, GetCenter()), item.Highlighted);
        DrawValue(GetNameEnd(name), value, Detail::ArrowWidth, item.Highlighted);
        EndRow();
        return item.Pressed;
    }

    // a link that has nothing to open now. it keeps the highlight, or that would jump to another row
    void EmptyLink(const char* name, const char* value, bool gets_focus = false)
    {
        ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        DrawItem(name, g.NavId == ImGui::GetID(name) && g.NavCursorVisible ? Look_Highlighted : Look_Plain);
        if (gets_focus)
            ImGui::FocusItem();
        ImGui::PopItemFlag();
        DrawValue(GetNameEnd(name), value, 0, false);
        EndRow();
    }

    template<typename F> bool Choice(const char* name, int* value, int count, F&& get_name)
    {
        const ImGuiID popup = ImHashStr("list", 0, ImGui::GetID(name));
        // the list has the highlight while it's open
        const Item item = DrawItem(name, ImGui::IsPopupOpen(popup, 0) ? Look_Open : Look_Plain);
        if (item.Pressed)
            ImGui::OpenPopupEx(popup);
        const bool changed = Detail::DrawChoices(popup, value, count, get_name, ImRect(m_Pos.x - Space, m_Pos.y, GetRight() + Space, m_Pos.y + Height), m_Width);
        Detail::DrawArrow(GetRight(), GetCenter(), item.Highlighted);
        DrawValue(GetNameEnd(name), get_name(*value), Detail::ArrowWidth, item.Highlighted);
        EndRow();
        return changed;
    }

    template<size_t N> bool Choice(const char* name, int* value, const char* const (&names)[N])
    {
        return Choice(name, value, N, [&](int i) { return names[i]; });
    }

    bool Slider(const char* name, int* value, int min, int max, const char* format)
    {
        return FormattedSlider(name, value, min, max, format);
    }

    bool Slider(const char* name, float* value, float min, float max, const char* format)
    {
        return FormattedSlider(name, value, min, max, format);
    }

    // for a few steps whose texts don't follow a number format. get_text gets each of them, the longest can be in the middle
    template<typename F> std::enable_if_t<std::is_invocable_v<F&, int>, bool> Slider(const char* name, int* value, int min, int max, F&& get_text)
    {
        float width = 0;
        for (int i = min; i <= max; i++)
            width = ImMax(width, GetTextWidth(get_text(i)));
        return DrawSlider(name, value, min, max, get_text, width);
    }

    // draw(id) submits one input using the supplied ID and returns whether its value changed.
    template<typename F> bool Field(const char* name, float width, F&& draw)
    {
        BeginRow();
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        const bool tapped = ImGui::InvisibleButton(name, ImVec2(m_Width - width, Height)) && !WasDragged();
        ImGui::PopItemFlag();
        // the field isn't transparent, so the highlight below it can only know if that was hovered in the last picture
        const std::string label = std::string("##") + name;
        const ImGuiID id = ImGui::GetID(label.c_str());
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        const bool highlighted = ImGui::IsItemHovered() || g.HoveredIdPreviousFrame == id || g.ActiveId == id || (g.NavId == id && g.NavCursorVisible);
        DrawBack(highlighted ? Look_Highlighted : Look_Plain, false);
        DrawName(name);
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

    // for more than one thing to press, each with its own highlight. they need this width together
    template<typename F> void Controls(const char* name, float width, F&& draw)
    {
        BeginRow();
        DrawBack(Look_Plain, false);
        DrawName(name);
        SetCursorToControl(width);
        draw();
        EndRow();
    }

private:

    template<typename T> bool FormattedSlider(const char* name, T* value, T min, T max, const char* format)
    {
        const auto text = [format](T number)
        {
            char out[32];
            snprintf(out, sizeof(out), format, number);
            return std::string(out);
        };
        return DrawSlider(name, value, min, max, text, ImMax(GetTextWidth(text(min)), GetTextWidth(text(max))));
    }

    static float GetTextWidth(const std::string& text) { return ImGui::CalcTextSize(text.c_str()).x; }

    // the number is next to it, where the handle can't cover it. get_text gets the new value
    template<typename T, typename F> bool DrawSlider(const char* name, T* value, T min, T max, F&& get_text, float text_width)
    {
        BeginRow();
        // without enough space, first the track gets shorter, then the name is cut off
        const float right = GetRight() - ImMax(NumberWidth, text_width + Gap), name_end = m_Pos.x + ImGui::CalcTextSize(name).x + Gap;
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
        const ImVec2 text_pos(m_Pos.x, y - ImGui::GetFontSize() / 2);
        ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), text_pos, ImVec2(left - Gap, m_Pos.y + Height), left - Gap, name, name + strlen(name), nullptr);
        const std::string text = get_text(*value);
        DrawValue(right, text.c_str(), 0, highlighted);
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
    static constexpr float Space = 10; // from the contents to the highlight

    float GetRight() const { return m_Pos.x + m_Width; }
    float GetCenter() const { return m_Pos.y + Height / 2; }
    void SetCursorToControl(float width) const { ImGui::SetCursorScreenPos(ImVec2(GetRight() - width, GetCenter() - ControlHeight / 2)); }

    void BeginRow()
    {
        ImGui::SetCursorPos(m_Start);
        m_Pos = ImGui::GetCursorScreenPos();
    }

    void EndRow()
    {
        m_Start.y += Height;
        ImGui::SetCursorPos(m_Start);
        ImGui::Dummy(ImVec2(m_Width, 0)); // a slider draws its number past the end of its item
        ImGui::SetCursorPos(m_Start);
    }

    // a line would touch the highlight of the row above or below it
    void DrawBack(Look look, bool held)
    {
        const float line = 2 * GetPixelSize();
        const ImRect box(m_Pos.x - Space, m_Pos.y - line / 2, GetRight() + Space, m_Pos.y + Height + line / 2);
        if (look == Look_Highlighted)
            Detail::DrawFocus(ImGui::GetWindowDrawList(), box, held);
        else if (look == Look_Open)
            ImGui::GetWindowDrawList()->AddRectFilled(box.Min, box.Max, HighlightColor, ControlRadius);
        else if (m_HasLine)
            DrawLine(m_Pos, m_Width);
        m_HasLine = look == Look_Plain;
    }

    Item DrawItem(const char* name, Look look = Look_Plain)
    {
        BeginRow();
        Item item;
        item.Pressed = Detail::FlatButtonBehavior(ImGui::GetID(name), ImRect(m_Pos.x, m_Pos.y, GetRight(), m_Pos.y + Height), 0, &item.Highlighted);
        if (item.Highlighted && look == Look_Plain)
            look = Look_Highlighted;
        item.Highlighted = look != Look_Plain;
        DrawBack(look, ImGui::IsItemActive());
        DrawName(name);
        return item;
    }

    void DrawName(const char* name) const
    {
        ImGui::GetWindowDrawList()->AddText(ImVec2(m_Pos.x, GetCenter() - ImGui::GetFontSize() / 2), ImGui::GetColorU32(ImGuiCol_Text), name);
    }

    float GetNameEnd(const char* name) const { return m_Pos.x + ImGui::CalcTextSize(name).x + 2 * Gap; }

    // it's cut off if it would start before min
    void DrawValue(float min, const char* text, float space, bool highlighted) const
    {
        const float right = GetRight() - space, x = ImMax(min, right - ImGui::CalcTextSize(text).x);
        ImGui::PushStyleColor(ImGuiCol_Text, highlighted ? IM_COL32_WHITE : DimColor);
        ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), ImVec2(x, GetCenter() - ImGui::GetFontSize() / 2), ImVec2(right, m_Pos.y + Height), right, text, text + strlen(text), nullptr);
        ImGui::PopStyleColor();
    }

    float  m_Width;
    ImVec2 m_Start, m_Pos; // of the row, in the window and on the screen
    bool   m_HasLine = false; // above the next row
};
}
