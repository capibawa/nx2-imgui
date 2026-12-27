// settings shared by the overlay, bundled plugins, mods and examples
#pragma once
#include "nx2-imgui/theme.h"
#include <type_traits>

static constexpr ImU32 DangerColor = IM_COL32(92, 40, 40, 255);
static constexpr ImU32 DangerHoveredColor = IM_COL32(150, 52, 48, 255);
static constexpr ImU32 DangerActiveColor = IM_COL32(120, 40, 38, 255);
static constexpr ImU32 DangerTextColor = IM_COL32(255, 200, 190, 255);

// the row or toolbar button owns the touch target
static constexpr ImVec2 SwitchSize(48, 28);

// for what can lose something
static inline bool DangerButton(const char* label, ImVec2 size)
{
    ImGui::PushStyleColor(ImGuiCol_Button, DangerColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, DangerHoveredColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, DangerActiveColor);
    ImGui::PushStyleColor(ImGuiCol_Text, DangerTextColor);
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(4);
    return pressed;
}

static inline void DrawSwitch(ImVec2 center, bool is_on)
{
    static constexpr float space = 4, radius = SwitchSize.y / 2;
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 pos(center.x - SwitchSize.x / 2, center.y - radius), end(pos.x + SwitchSize.x, pos.y + SwitchSize.y);
    list->AddRectFilled(pos, end, ImGui::GetColorU32(is_on ? MainHoveredColor : FieldColor), radius);
    if (!is_on)
        list->AddRect(pos, end, ImGui::GetColorU32(OutlineColor), radius, 2 * GetPixelSize());
    list->AddCircleFilled(ImVec2(is_on ? end.x - radius : pos.x + radius, center.y), radius - space, ImGui::GetColorU32(is_on ? IM_COL32_WHITE : DimColor));
}

// for a row with other buttons. press can fail, so it's drawn as what is_on says after that
template<typename F> static inline void SwitchButton(const char* label, float width, const bool& is_on, F&& press)
{
    bool highlighted;
    if (FlatButton(label, ImVec2(width, ControlHeight), ImVec2(0, -2), &highlighted))
        press();
    DrawSwitch(ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter(), is_on);
}

// a switch and its label share one target in a toolbar
static inline float SwitchWidth(const char* label) { return ImGui::CalcTextSize(label).x + Gap + SwitchSize.x; }

static inline bool InlineSwitch(const char* label, bool* value)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float width = SwitchWidth(label);
    bool highlighted;
    const bool pressed = FlatButton(label, ImVec2(width, ControlHeight), ImVec2(-4, -2), &highlighted);
    if (pressed)
        *value = !*value;
    ImGui::GetWindowDrawList()->AddText(ImVec2(pos.x, pos.y + (ControlHeight - ImGui::GetFontSize()) / 2), ImGui::GetColorU32(ImGuiCol_Text), label);
    DrawSwitch(ImVec2(pos.x + width - SwitchSize.x / 2, pos.y + ControlHeight / 2), *value);
    return pressed;
}

// draw the accepted value, also when a setting couldn't be saved
template<typename F> static inline void SwitchWithHint(const char* name, const char* hint, float width, const bool& value, F&& press)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::PushID(name);
    if (RowButton(ImVec2(width, RowHeight), true))
        press();
    ImGui::PopID();
    DrawRowText(pos, width, 0, width - SwitchSize.x - Gap, DimColor, name, hint);
    DrawSwitch(ImVec2(pos.x + width - SwitchSize.x / 2, pos.y + RowHeight / 2), value);
}

// rows with a name on the left and what it's set to on the right. most are a single item, so a finger can tap all of it.
// only a slider has to be touched at its track, or a tap on its name would change it
class SettingRows
{
public:
    static constexpr float Height = ControlHeight + 8, TrackWidth = 224, NumberWidth = 64;

    explicit SettingRows(float width) : m_Width(width), m_Start(ImGui::GetCursorPos()) {}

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
        DrawValue(name, value, ArrowWidth, item.Highlighted);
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
        DrawValue(name, value, 0, false);
        EndRow();
    }

    template<typename F> void Choice(const char* name, int* value, int count, F&& get_name)
    {
        const ImGuiID popup = ImHashStr("list", 0, ImGui::GetID(name));
        // the list has the highlight while it's open
        const Item item = DrawItem(name, ImGui::IsPopupOpen(popup, 0) ? Look_Open : Look_Plain);
        if (item.Pressed)
            ImGui::OpenPopupEx(popup);
        DrawChoices(popup, value, count, get_name);
        const ImVec2 arrow(GetRight() - 5, GetCenter()), points[] = { ImVec2(arrow.x - 5, arrow.y - 2), ImVec2(arrow.x, arrow.y + 3), ImVec2(arrow.x + 5, arrow.y - 2) };
        ImGui::GetWindowDrawList()->AddPolyline(points, IM_COUNTOF(points), ImGui::GetColorU32(item.Highlighted ? AccentColor : DimColor), 2);
        DrawValue(name, get_name(*value), ArrowWidth, item.Highlighted);
        EndRow();
    }

    // in a toolbar or a table cell, the field itself has to show where to press
    template<typename F> static void CompactChoice(const char* id, int* value, int count, F&& get_name)
    {
        ImGui::SetNextWindowSizeConstraints(ImVec2(MinPopupWidth, 0), ImVec2(FLT_MAX, 8 * ControlHeight + 2 * PopupPadding));
        ImGui::PushStyleVarY(ImGuiStyleVar_WindowPadding, PopupPadding);
        const bool is_open = ImGui::BeginCombo(id, get_name(*value));
        ImGui::PopStyleVar();
        if (is_open)
            DrawOptions(ImGui::GetContentRegionAvail().x, value, count, get_name);
    }

    void Slider(const char* name, float* value, float min, float max, const char* format)
    {
        const auto text = [format](float number)
        {
            char out[32];
            snprintf(out, sizeof(out), format, number);
            return std::string(out);
        };
        DrawSlider(name, value, min, max, text, ImMax(NumberWidth, ImGui::CalcTextSize(text(max).c_str()).x + Gap));
    }

    template<typename F> void Slider(const char* name, int* value, int min, int max, F&& get_text)
    {
        DrawSlider(name, value, min, max, get_text, NumberWidth);
    }

    // for text. draw submits an InputText() with this label
    template<typename F> void Field(const char* name, const char* label, float width, F&& draw)
    {
        BeginRow();
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        const bool tapped = ImGui::InvisibleButton(name, ImVec2(m_Width - width, Height)) && !WasDragged();
        ImGui::PopItemFlag();
        // the field isn't transparent, so the highlight below it can only know if that was hovered in the last picture
        const ImGuiID id = ImGui::GetID(label);
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        const bool highlighted = ImGui::IsItemHovered() || g.HoveredIdPreviousFrame == id || g.ActiveId == id || (g.NavId == id && g.NavCursorVisible);
        DrawBack(highlighted ? Look_Highlighted : Look_Plain, false);
        DrawName(name);
        SetCursorToControl(width);
        ImGui::SetNextItemWidth(width);
        if (tapped)
            ImGui::SetKeyboardFocusHere();
        ImGui::PushStyleColor(ImGuiCol_NavCursor, 0);
        draw();
        ImGui::PopStyleColor();
        EndRow();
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
    // the number is next to it, where the handle can't cover it. get_text gets the new value
    template<typename T, typename F> void DrawSlider(const char* name, T* value, T min, T max, F&& get_text, float number_width)
    {
        static constexpr float handle = 20, padding = 2; // imgui has the same one
        BeginRow();
        const float left = GetRight() - number_width - TrackWidth, y = GetCenter();
        // imgui's own isn't visible, so it can come before the highlight below it
        ImGui::SetCursorScreenPos(ImVec2(left, y - ControlHeight / 2));
        ImGui::SetNextItemWidth(TrackWidth);
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, handle);
        static constexpr ImGuiCol colors[] = { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_NavCursor };
        for (const ImGuiCol color : colors)
            ImGui::PushStyleColor(color, 0);
        ImGui::PushID(name); // imgui would leave space for a label
        static constexpr bool integer = std::is_same_v<T, int>;
        ImGui::SliderScalar("##slider", integer ? ImGuiDataType_S32 : ImGuiDataType_Float, value, &min, &max, "", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
        ImGui::PopID();
        ImGui::PopStyleColor(IM_COUNTOF(colors));
        ImGui::PopStyleVar();
        const bool held = ImGui::IsItemActive(), highlighted = held || ImGui::IsItemHovered();
        DrawBack(highlighted ? Look_Highlighted : Look_Plain, held);
        DrawName(name);

        // imgui makes its handle wider if there are only a few steps
        const float grab = integer ? ImMax((TrackWidth - 2 * padding) / (max - min + 1), handle) : handle;
        const float space = padding + grab / 2;
        const float x = ImLerp(left + space, left + TrackWidth - space, (float)(*value - min) / (max - min));
        ImDrawList* list = ImGui::GetWindowDrawList();
        list->AddRectFilled(ImVec2(left + padding, y - 3), ImVec2(left + TrackWidth - padding, y + 3), ImGui::GetColorU32(highlighted ? MenuColor : ButtonColor), 3);
        list->AddRectFilled(ImVec2(left + padding, y - 3), ImVec2(x, y + 3), ImGui::GetColorU32(AccentColor), 3);
        list->AddCircleFilled(ImVec2(x, y), handle / 2, ImGui::GetColorU32(IM_COL32_WHITE));
        const std::string text = get_text(*value);
        DrawValue(name, text.c_str(), 0, highlighted);
        EndRow();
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
    static constexpr float MinPopupWidth = 232, PopupPadding = 4, TextX = 14, CheckWidth = 40;
    static constexpr float Space = 10, ArrowWidth = 24; // from what is in a row to its highlight, and what an arrow takes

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
            DrawFocus(ImGui::GetWindowDrawList(), box, held);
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
        item.Pressed = FlatButtonBehavior(ImGui::GetID(name), ImRect(m_Pos.x, m_Pos.y, GetRight(), m_Pos.y + Height), 0, &item.Highlighted);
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

    // it's cut off if it would touch the name
    void DrawValue(const char* name, const char* text, float space, bool highlighted) const
    {
        const float min = m_Pos.x + ImGui::CalcTextSize(name).x + 2 * Gap, right = GetRight() - space, x = ImMax(min, right - ImGui::CalcTextSize(text).x);
        ImGui::PushStyleColor(ImGuiCol_Text, highlighted ? IM_COL32_WHITE : DimColor);
        ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), ImVec2(x, GetCenter() - ImGui::GetFontSize() / 2), ImVec2(right, m_Pos.y + Height), right, text, text + strlen(text), nullptr);
        ImGui::PopStyleColor();
    }

    // below the right end of the row, or above it if there's more space
    template<typename F> void DrawChoices(ImGuiID popup, int* value, int count, F&& get_name) const
    {
        float width = MinPopupWidth - 2 * PopupPadding;
        for (int i = 0; i < count; i++)
            width = ImMax(width, TextX + ImGui::CalcTextSize(get_name(i)).x + CheckWidth);
        width = ImMin(width, m_Width);
        const float right = GetRight() + Space;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(PopupPadding, PopupPadding));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(PopupPadding, PopupPadding)); // a combo takes the space at its sides from this one
        const bool is_open = ImGui::BeginComboPopup(popup, ImRect(right - width - 2 * PopupPadding, m_Pos.y, right, m_Pos.y + Height), ImGuiComboFlags_HeightLargest);
        ImGui::PopStyleVar(2);
        if (is_open)
            DrawOptions(width, value, count, get_name);
    }

    template<typename F> static void DrawOptions(float width, int* value, int count, F&& get_name)
    {
        ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 0);
        ImDrawList* list = ImGui::GetWindowDrawList();
        for (int i = 0; i < count; i++)
        {
            ImGui::PushID(i);
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const float y = pos.y + ControlHeight / 2, text_end = pos.x + width - CheckWidth;
            const char* text = get_name(i);
            bool highlighted;
            if (FlatButton("choice", ImVec2(width, ControlHeight), ImVec2(2, 2), &highlighted))
            {
                *value = i;
                ImGui::CloseCurrentPopup();
            }
            if (i == *value)
            {
                ImGui::SetItemDefaultFocus();
                ImGui::RenderCheckMark(list, ImVec2(pos.x + width - 30, y - 8), AccentColor, 16);
            }
            ImGui::PushStyleColor(ImGuiCol_Text, i == *value ? AccentColor : IM_COL32_WHITE);
            ImGui::RenderTextEllipsis(list, ImVec2(pos.x + TextX, y - ImGui::GetFontSize() / 2), ImVec2(text_end, pos.y + ControlHeight), text_end, text, text + strlen(text), nullptr);
            ImGui::PopStyleColor();
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
        ImGui::EndCombo();
    }

    float  m_Width;
    ImVec2 m_Start, m_Pos; // of the row, in the window and on the screen
    bool   m_HasLine = false; // above the next row
};

// a bar at the bottom of a window that doesn't scroll. nothing can be below it
template<typename F> static inline void Footer(F&& draw)
{
    static constexpr float space = (RowHeight - ControlHeight) / 2;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImVec2 start = ImGui::GetCursorPos();
    const ImVec2 pos(window->Pos.x, ImGui::GetCursorScreenPos().y), end(window->Pos.x + window->Size.x, pos.y + RowHeight);
    ImGui::PushClipRect(pos, end, false);
    ImGui::GetWindowDrawList()->AddRectFilled(pos, end, PanelColor, ImGui::GetStyle().WindowRounding, ImDrawFlags_RoundCornersBottom);
    DrawLine(pos, window->Size.x);
    ImGui::PopClipRect();
    ImGui::SetCursorPos(ImVec2(start.x, start.y + space));
    draw();
    // the window adds its own space below, which is more than this has
    window->DC.CursorMaxPos.y = end.y - ImGui::GetStyle().WindowPadding.y;
    ImGui::SetCursorPos(start); // or what is drawn after it would make the window higher again
}
