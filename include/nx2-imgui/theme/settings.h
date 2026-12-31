#pragma once
#include "buttons.h"
#include "controls.h"
#include <string.h>

namespace Theme
{
// rows with a name on the left and its value on the right. all of a row can be tapped, except for sliders,
// where only the track changes the value.
// after a row, its control is imgui's last item, for functions like ImGui::IsItemDeactivatedAfterEdit()
class Settings
{
public:
    static constexpr float Height = ControlHeight + 8, TrackWidth = 224, MinTrackWidth = 96, NumberWidth = 64;

    explicit Settings(float width) : m_Width(width), m_Start(ImGui::GetCursorPos()) {}

    // the hint is smaller text below the name
    template<typename T> bool Switch(const char* name, T* value, const char* hint = "")
    {
        const bool pressed = BeginSwitch(name, hint);
        if (pressed)
            *value = !*value;
        DrawSwitch(ImVec2(GetRight() - SwitchSize.x / 2, GetCenter()), *value);
        EndRow();
        return pressed;
    }

    // only returns true if it was pressed, for changes that can fail
    bool Switch(const char* name, bool is_on, const char* hint = "")
    {
        const bool pressed = BeginSwitch(name, hint);
        DrawSwitch(ImVec2(GetRight() - SwitchSize.x / 2, GetCenter()), is_on);
        EndRow();
        return pressed;
    }

    // for opening another page. with a color, the value gets a dot too, for example if there's an update
    bool Link(const char* name, const char* value = "", ImU32 color = 0)
    {
        const Item item = DrawItem(name);
        DrawChevron(ImVec2(GetRight() - 4, GetCenter() + Detail::LetterOffset), item.Highlighted);
        DrawNameAndValue(name, value, Detail::ArrowWidth, item.Highlighted, color);
        EndRow();
        return item.Pressed;
    }

    // can't be pressed. if the row was a link before, it keeps the highlight, or that would jump to another row
    void Text(const char* name, const char* value)
    {
        ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        DrawItem(name, g.NavId == ImGui::GetID(name) && g.NavCursorVisible ? Look_Highlighted : Look_Plain);
        ImGui::PopItemFlag();
        DrawNameAndValue(name, value, 0, false);
        EndRow();
    }

    // smaller text below a name. it can start with buttons to press together, like KeyHint()
    struct Hint
    {
        ImGuiKey    Keys[3] = {};
        int         KeyCount = 0;
        const char* Text;

        Hint(const char* text = "") : Text(text) {}
        template<size_t N> Hint(const ImGuiKey (&keys)[N], const char* text) : KeyCount(N), Text(text)
        {
            static_assert(N <= IM_COUNTOF(Keys));
            for (size_t i = 0; i < N; i++)
                Keys[i] = keys[i];
        }
    };

    // get_name returns the name of an index, as a const char* or std::string
    template<typename F> bool Choice(const char* name, int* value, int count, F&& get_name, const Hint& hint = {})
    {
        const ImGuiID popup = ImHashStr("list", 0, ImGui::GetID(name));
        // the highlight is in the list while it's open
        const Item item = DrawItem(name, ImGui::IsPopupOpen(popup, 0) ? Look_Open : Look_Plain, *hint.Text ? RowHeight : Height);
        if (item.Pressed)
            ImGui::OpenPopupEx(popup);
        const bool changed = Detail::DrawChoices(popup, value, count, get_name, ImRect(m_Pos.x - RowPadding, m_Pos.y, GetRight() + RowPadding, m_Pos.y + m_Height), m_Width);
        if (*hint.Text)
        {
            DrawHint(hint, m_Width);
            m_Height = 2 * HintNameTop + ImGui::GetFontSize(); // the rest is centered on the first line
        }
        Detail::DrawArrow(GetRight(), GetCenter(), item.Highlighted);
        DrawNameAndValue(name, Detail::AsText(get_name(*value)), Detail::ArrowWidth, item.Highlighted);
        m_Height = *hint.Text ? RowHeight : Height;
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

    // get_text returns the text for a value. it's called for all of them in each frame to find the longest, so only use it for a few steps
    template<typename F> std::enable_if_t<std::is_invocable_v<F&, int>, bool> Slider(const char* name, int* value, int min, int max, F&& get_text)
    {
        float width = 0;
        for (int i = min; i <= max; i++)
            width = ImMax(width, GetTextWidth(get_text(i)));
        return DrawSlider(name, value, min, max, get_text, width);
    }

    // for one input of imgui. draw(id) has to use that id, and returns true if the value changed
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
        // the highlight has to be drawn before the field, so it uses the last frame to know if the field was hovered
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        const bool highlighted = hovered || g.HoveredIdPreviousFrame == id || g.ActiveId == id || (g.NavId == id && g.NavCursorVisible);
        DrawBack(highlighted ? Look_Highlighted : Look_Plain, false);
        DrawName(name, box.GetWidth() - Gap);
        SetCursorToControl(width);
        ImGui::SetNextItemWidth(width);
        if (tapped)
            ImGui::SetKeyboardFocusHere();
        // in the light theme, the usual color is nearly that of the highlight
        static constexpr Color on_highlight = { Detail::FieldColor.Dark, Detail::MenuColor.Light };
        ImGui::PushStyleColor(ImGuiCol_NavCursor, 0);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, highlighted ? on_highlight : Detail::FieldColor);
        const bool changed = draw(label.c_str());
        ImGui::PopStyleColor(2);
        EndRow();
        return changed;
    }

    // for several controls, each with its own highlight. width is for all of them together,
    // and ImGui::SameLine() puts them next to each other
    template<typename F> void Controls(const char* name, float width, F&& draw)
    {
        BeginRow();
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

    // the number is next to the track, where the handle can't cover it
    template<typename T, typename F> bool DrawSlider(const char* name, T* value, T min, T max, F&& get_text, float text_width)
    {
        BeginRow();
        // if there isn't enough space, the track gets shorter first, then the name is cut off
        const float right = GetRight() - ImMax(NumberWidth, text_width + Gap), name_end = m_Pos.x + GetNameWidth(name) + Gap;
        const float track = ImClamp(right - name_end, MinTrackWidth, TrackWidth), left = right - track, y = GetCenter();
        // imgui's slider is invisible, so it can come before the highlight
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
        Look_Open, // the highlight is in its list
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
        // a slider's item ends before its number. this also adds the usual space after the last row, or the next item would touch its highlight
        ImGui::Dummy(ImVec2(m_Width, 0));
        g.LastItemData = item;
    }

    void DrawBack(Look look, bool held)
    {
        const float line = 2 * GetPixelSize();
        const ImRect box(m_Pos.x - RowPadding, m_Pos.y - line / 2, GetRight() + RowPadding, m_Pos.y + m_Height + line / 2);
        if (look == Look_Highlighted)
            Detail::DrawFocus(ImGui::GetWindowDrawList(), box, held);
        else if (look == Look_Open)
            ImGui::GetWindowDrawList()->AddRectFilled(box.Min, box.Max, HighlightColor, ControlRadius);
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

    static constexpr float HintNameTop = 9; // of the name, if there is a hint below it

    void DrawHint(const Hint& hint, float width) const
    {
        const ImVec2 pos(m_Pos.x, m_Pos.y + 33);
        ImGui::PushFont(nullptr, SmallTextSize);
        if (hint.KeyCount == 0)
            DrawText(pos, width, hint.Text, DimColor);
        else
        {
            ImGuiContext& g = *ImGui::GetCurrentContext();
            const ImGuiLastItemData item = g.LastItemData;
            ImGui::SetCursorScreenPos(pos);
            Detail::KeyHint(hint.Keys, hint.KeyCount, hint.Text);
            g.LastItemData = item;
        }
        ImGui::PopFont();
    }

    bool BeginSwitch(const char* name, const char* hint)
    {
        const Item item = DrawItem(name, Look_Plain, *hint ? RowHeight : Height);
        const float width = m_Width - SwitchSize.x - Gap;
        if (*hint)
        {
            Detail::DrawText(ImVec2(m_Pos.x, m_Pos.y + HintNameTop), width, name, ImGui::FindRenderedTextEnd(name));
            DrawHint(hint, width);
        }
        else
            DrawName(name, width);
        return item.Pressed;
    }

    static float GetNameWidth(const char* name) { return ImGui::CalcTextSize(name, nullptr, true).x; }

    // if both texts are long, each gets half of the row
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

    float  m_Width, m_Height = Height;
    ImVec2 m_Start, m_Pos; // of the current row, in the window and on the screen
};
}
