#define IMGUI_DEFINE_MATH_OPERATORS
#include "keyboard.h"
#include "clock.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "mouse_control.h"
#include "nx2-imgui/theme/accents.h"
#include "nx2-imgui/theme/buttons.h"
#include "ui.h"
#include <algorithm>
#include <array>
#include <limits.h>
#include <math.h>
#include <span>
#include <stdint.h>
#include <string.h>
#include <string>
#include <utility>

static constexpr int LetterRows = 4, MaxAccents = 10;
static constexpr float KeyWidth = 84, KeyHeight = 60, KeySpace = 8, Padding = 16, TextHeight = 50, LetterSize = 26, ButtonSize = 14;
static constexpr float MaxNameWidth = 300, NameSpace = 20;
static constexpr u64 RepeatDelayNs = 400000000, RepeatNs = 60000000;
static constexpr int MaxNameFrames = 4;

static constexpr Theme::Color DisabledColor = { IM_COL32(255, 255, 255, 60), IM_COL32(0, 0, 0, 80) };

enum Action
{
    Action_Type,
    Action_Delete,
    Action_Left,
    Action_Right,
    Action_Shift,
    Action_Letters,
    Action_Cancel,
    Action_Done,
};

enum Letters { Letters_Small, Letters_Large, Letters_Symbols, Letters_Number };
enum Shift { Shift_Off, Shift_Once, Shift_Locked };

struct Key
{
    int         X, Y, Width;
    Action      Does;
    char16_t    Letter;
    const char* Label;
    u64         Button; // does the same
    const char* ButtonName; // if there's no icon for it
    ImWchar     ButtonIcon;
    bool        Repeats;
};

static constexpr const char* LetterKeys[][LetterRows] =
{
    { "1234567890", "qwertyuiop", "asdfghjkl'", "zxcvbnm,.-_" },
    { "1234567890", "QWERTYUIOP", "ASDFGHJKL\"", "ZXCVBNM;:!?" },
    { "1234567890", "!@#$%^&*()", "-_=+[]{}\\|", "/?.`;:'\"<>~" },
};

static constexpr Key TextKeys[] =
{
    { 10, 0, 1, Action_Delete,  0,   "Del",    HidNpadButton_B,     "B", 0xE0E1, true },
    { 10, 1, 1, Action_Left,    0,   "",       HidNpadButton_L,     "L", 0xE0E4, true },
    { 10, 2, 1, Action_Right,   0,   "",       HidNpadButton_R,     "R", 0xE0E5, true },
    { 0,  4, 1, Action_Shift,   0,   "Shift",  HidNpadButton_X,     "X", 0xE0E2, false },
    { 1,  4, 1, Action_Letters, 0,   "",       0,                   "",  0,      false },
    { 2,  4, 5, Action_Type,    ' ', "Space",  HidNpadButton_Y,     "Y", 0xE0E3, false },
    { 7,  4, 2, Action_Cancel,  0,   "Cancel", HidNpadButton_Minus, "-", 0xE0F0, false },
    { 9,  4, 2, Action_Done,    0,   "OK",     HidNpadButton_Plus,  "+", 0xE0EF, false },
};

// the digits are in the same order as in the cheats menu
static constexpr const char* DecimalKeys[LetterRows] = { "789-", "456.", "123", "0" };
static constexpr const char* HexKeys[LetterRows] = { "789AB", "456CD", "123EF", "" };

// where they are in the other one: at the right, and in the last row
static constexpr std::array<Key, 6> GetNumberKeys(int columns, const Key& more)
{
    const int last = columns - 1;
    return
    { {
        { last,     0, 1, Action_Delete, 0, "Del",    HidNpadButton_B,     "B", 0xE0E1, true },
        { last,     1, 1, Action_Left,   0, "",       HidNpadButton_L,     "L", 0xE0E4, true },
        { last,     2, 1, Action_Right,  0, "",       HidNpadButton_R,     "R", 0xE0E5, true },
        { last - 3, 3, 2, Action_Cancel, 0, "Cancel", HidNpadButton_Minus, "-", 0xE0F0, false },
        { last - 1, 3, 2, Action_Done,   0, "OK",     HidNpadButton_Plus,  "+", 0xE0EF, false },
        more,
    } };
}
static constexpr auto DecimalOtherKeys = GetNumberKeys(5, { 3, 2, 1, Action_Letters, 0, "", 0, "", 0, false });
static constexpr auto HexOtherKeys = GetNumberKeys(6, { 0, 3, 2, Action_Type, '0', nullptr, 0, "", 0, false });

struct Layout
{
    int                  Columns, Rows;
    const char* const*   Letters;
    std::span<const Key> Keys; // the others
    float GetWidth() const { return Columns * (KeyWidth + KeySpace) - KeySpace; }
    float GetHeight() const { return Rows * (KeyHeight + KeySpace) - KeySpace; }
    float GetLeft() const { return (1280 - GetWidth()) / 2; }
    float GetTop() const { return 720 - 8 - Padding - GetHeight(); }
};

static struct
{
    bool        Open;
    bool        WaitRelease; // what opened or closed it is still held, and must do nothing else
    ImGuiID     Field;       // the last one it opened for
    int         Flags;       // ImGuiInputTextFlags
    int         MaxSize;     // in bytes
    std::string Name;
    int         NameFrames;  // how long to look for the name
    std::string Text;
    int         Cursor;      // in the text
    bool        Selected;    // all of the text, what is typed replaces it
    Letters     Shown;
    Shift       Shifted;
    int         X, Y;        // the key that the controller is on
    bool        HighlightShown;
    u64         LastButtons;
    u64         Direction;   // of the left stick
    u64         RepeatAt;    // or show the accents
    bool        WasTouching;
    int         TouchedX, TouchedY;
    char16_t    Held;        // the letter that was just typed, if its key can still be down
    int         HeldX, HeldY;
    std::u16string Accents;  // of the held letter, instead of the keys above it. empty if they aren't shown
} g_Keyboard;

static bool IsNumber()
{
    // imgui only sets the last one for its own fields for numbers, also for those without a filter
    return g_Keyboard.Flags & (ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_CharsScientific | ImGuiInputTextFlags_CharsHexadecimal | (int)ImGuiInputTextFlags_LocalizeDecimalPoint);
}

static Layout GetLayout()
{
    const auto& k = g_Keyboard;
    if (k.Shown != Letters_Number)
        return { 11, 5, LetterKeys[k.Shown], TextKeys };
    if (k.Flags & ImGuiInputTextFlags_CharsHexadecimal)
        return { 6, 4, HexKeys, HexOtherKeys };
    return { 5, 4, DecimalKeys, DecimalOtherKeys };
}

static int GetAccentsX() { return std::min(g_Keyboard.HeldX, MaxAccents - (int)g_Keyboard.Accents.size()); }

static bool IsAccent(int x, int y)
{
    const auto& k = g_Keyboard;
    return y == k.HeldY - 1 && x >= GetAccentsX() && x < GetAccentsX() + (int)k.Accents.size();
}

static bool FindKey(int x, int y, Key* out)
{
    const Layout layout = GetLayout();
    for (const Key& key : layout.Keys)
        if (y == key.Y && x >= key.X && x < key.X + key.Width)
        {
            *out = key;
            return true;
        }
    if (x < 0 || y < 0 || y >= LetterRows)
        return false;
    if (IsAccent(x, y))
    {
        *out = { x, y, 1, Action_Type, g_Keyboard.Accents[x - GetAccentsX()], nullptr, 0, "", 0, false };
        return true;
    }
    const char* row = layout.Letters[y];
    if (x >= (int)strlen(row))
        return false;
    *out = { x, y, 1, Action_Type, (char16_t)row[x], nullptr, 0, "", 0, false };
    // the field has this flag if its old number has large ones
    if (g_Keyboard.Shown == Letters_Number && row[x] >= 'A' && (g_Keyboard.Flags & ImGuiInputTextFlags_CharsUppercase) == 0)
        out->Letter += 'a' - 'A';
    return true;
}

static ImRect GetRect(const Key& key)
{
    const Layout layout = GetLayout();
    const ImVec2 pos(layout.GetLeft() + key.X * (KeyWidth + KeySpace), layout.GetTop() + key.Y * (KeyHeight + KeySpace));
    return ImRect(pos, ImVec2(pos.x + key.Width * (KeyWidth + KeySpace) - KeySpace, pos.y + KeyHeight));
}

// the same as in imgui's InputTextFilterCharacter
static bool IsAllowed(char16_t c)
{
    const int flags = g_Keyboard.Flags;
    const bool is_digit = c >= '0' && c <= '9', is_math = c == '.' || c == '-' || c == '+' || c == '*' || c == '/';
    if (flags & ImGuiInputTextFlags_CharsDecimal && !is_digit && !is_math)
        return false;
    if (flags & ImGuiInputTextFlags_CharsScientific && !is_digit && !is_math && c != 'e' && c != 'E')
        return false;
    if (flags & ImGuiInputTextFlags_CharsHexadecimal && !is_digit && !(c >= 'a' && c <= 'f') && !(c >= 'A' && c <= 'F'))
        return false;
    return c != ' ' || (flags & ImGuiInputTextFlags_CharsNoBlank) == 0;
}

static bool IsEnabled(const Key& key) { return key.Does != Action_Type || IsAllowed(key.Letter); }

static void SetLetters(Letters letters, Shift shift)
{
    g_Keyboard.Shown = letters;
    g_Keyboard.Shifted = shift;
}

// after a press on the key for them
static Letters GetNextLetters()
{
    switch (g_Keyboard.Shown)
    {
    case Letters_Number:  return IsAllowed('e') ? Letters_Small : Letters_Symbols;
    case Letters_Symbols: return IsNumber() ? Letters_Number : Letters_Small;
    default:              return Letters_Symbols;
    }
}

static void ResetHighlight()
{
    g_Keyboard.X = 1;
    g_Keyboard.Y = g_Keyboard.Shown == Letters_Number || IsAllowed('w') ? 1 : 0; // or on a digit
}

static void MoveCursor(int dir)
{
    auto& k = g_Keyboard;
    const char* text = k.Text.c_str();
    if (std::exchange(k.Selected, false))
        k.Cursor = dir < 0 ? 0 : (int)k.Text.size();
    else if (dir < 0 && k.Cursor > 0)
        k.Cursor = (int)(ImTextFindPreviousUtf8Codepoint(text, text + k.Cursor) - text);
    else if (dir > 0 && k.Cursor < (int)k.Text.size())
    {
        unsigned int c;
        k.Cursor += ImTextCharFromUtf8(&c, text + k.Cursor, text + k.Text.size());
    }
}

static void Clear()
{
    g_Keyboard.Text.clear();
    g_Keyboard.Cursor = 0;
    g_Keyboard.Selected = false;
}

static void Delete()
{
    auto& k = g_Keyboard;
    if (k.Selected)
        return Clear();
    const int end = k.Cursor;
    MoveCursor(-1);
    k.Text.erase(k.Cursor, end - k.Cursor);
}

static void Type(const Key& key)
{
    auto& k = g_Keyboard;
    char16_t c = key.Letter;
    char text[5];
    if (c >= 'a' && c <= 'z' && k.Flags & ImGuiInputTextFlags_CharsUppercase)
        c -= 'a' - 'A';
    const int size = ImTextCharToUtf8(text, c);
    if (!IsAllowed(c) || (k.Selected ? 0 : (int)k.Text.size()) + size >= k.MaxSize)
        return;
    if (k.Selected)
        Clear();
    k.Text.insert(k.Cursor, text);
    k.Cursor += size;
    k.Held = c;
    k.HeldX = key.X;
    k.HeldY = key.Y;
    if (k.Shifted == Shift_Once)
        SetLetters(Letters_Small, Shift_Off);
}

// once the key of a letter was held long enough. only those that the font has
static void ShowAccents()
{
    auto& k = g_Keyboard;
    const char16_t letter = std::exchange(k.Held, 0);
    // the letter is in the text already, and an accented one needs another byte
    if ((int)k.Text.size() + 1 >= k.MaxSize)
        return;
    for (const auto& key : Theme::Detail::AccentKeys)
        if (key.Letter == letter)
            for (const char16_t* c = key.Accents; *c != 0; c++)
                if (IsAllowed(*c) && ImGui::GetDefaultFont()->IsGlyphInFont(*c))
                    k.Accents += *c;
    if (k.Accents.empty())
        return;
    k.X = k.HeldX;
    k.Y = k.HeldY - 1;
}

static void HideAccents()
{
    auto& k = g_Keyboard;
    if (k.Accents.empty())
        return;
    k.Accents.clear();
    k.X = k.HeldX;
    k.Y = k.HeldY;
}

// the field is still active, so it takes the text as if it came from a real keyboard
static void SendText()
{
    const auto& k = g_Keyboard;
    ImGuiInputTextState* state = ImGui::GetInputTextState(k.Field);
    if (state == nullptr || ImGui::GetActiveID() != k.Field)
        return;
    ImGuiIO& io = ImGui::GetIO();
    const auto press = [&](ImGuiKey key)
    {
        io.AddKeyEvent(key, true);
        io.AddKeyEvent(key, false);
    };
    if (const std::string old = state->TextA.Data; k.Text != old)
    {
        // only what changed, imgui doesn't take all characters that can already be in the text
        const auto is_inside = [](const std::string& text, size_t i) { return i < text.size() && (text[i] & 0xC0) == 0x80; };
        const size_t shorter = std::min(old.size(), k.Text.size());
        size_t start = 0, same_end = 0;
        while (start < shorter && old[start] == k.Text[start])
            start++;
        while (start > 0 && (is_inside(old, start) || is_inside(k.Text, start)))
            start--;
        while (same_end < shorter - start && old[old.size() - 1 - same_end] == k.Text[k.Text.size() - 1 - same_end])
            same_end++;
        while (same_end > 0 && is_inside(old, old.size() - same_end))
            same_end--;
        state->SetSelection((int)start, (int)(old.size() - same_end));
        const std::string changed = k.Text.substr(start, k.Text.size() - same_end - start);
        if (changed.empty())
            press(ImGuiKey_Delete);
        io.AddInputCharactersUTF8(changed.c_str());
    }
    press(ImGuiKey_Enter);
}

static void Do(const Key& key)
{
    auto& k = g_Keyboard;
    const bool is_accent = IsAccent(key.X, key.Y);
    HideAccents();
    k.Held = 0;
    switch (key.Does)
    {
    case Action_Type:
        if (is_accent)
            Delete(); // the letter that was held
        Type(key);
        break;
    case Action_Delete:
        Delete();
        break;
    case Action_Left:
        MoveCursor(-1);
        break;
    case Action_Right:
        MoveCursor(1);
        break;
    case Action_Shift:
        if (k.Shifted == Shift_Locked)
            SetLetters(Letters_Small, Shift_Off);
        else
            SetLetters(Letters_Large, k.Shifted == Shift_Once ? Shift_Locked : Shift_Once);
        break;
    case Action_Letters:
        SetLetters(GetNextLetters(), Shift_Off);
        if (!IsNumber())
            break;
        // the keys are elsewhere now
        ResetHighlight();
        k.TouchedX = k.TouchedY = -1;
        break;
    case Action_Done:
        SendText();
        k.Open = false;
        break;
    case Action_Cancel:
        Keyboard_Close();
        break;
    }
    k.WaitRelease |= !k.Open;
}

static void MoveHighlight(int x, int y)
{
    auto& k = g_Keyboard;
    if (const int count = (int)k.Accents.size(); count > 0)
    {
        k.X = GetAccentsX() + (k.X - GetAccentsX() + x + count) % count;
        return;
    }
    const Layout layout = GetLayout();
    Key key;
    FindKey(k.X, k.Y, &key);
    if (x != 0)
        k.X = ((x > 0 ? key.X + key.Width : key.X - 1) + layout.Columns) % layout.Columns;
    k.Y = (k.Y + y + layout.Rows) % layout.Rows;
}

// for what is held
static bool IsRepeated(u64 now)
{
    if (now < g_Keyboard.RepeatAt)
        return false;
    g_Keyboard.RepeatAt = now + RepeatNs;
    return true;
}

static void UpdateButtons(u64 buttons, u64 now)
{
    static constexpr u64 moves = HidNpadButton_Left | HidNpadButton_Up | HidNpadButton_Right | HidNpadButton_Down;
    auto& k = g_Keyboard;
    u64 repeating = moves;
    for (const Key& key : GetLayout().Keys)
        if (key.Repeats)
            repeating |= key.Button;
    u64 pressed = buttons & ~k.LastButtons;
    k.LastButtons = buttons;
    if (pressed != 0)
    {
        k.RepeatAt = now + RepeatDelayNs;
        k.Held = 0;
    }
    else if (buttons & HidNpadButton_A && k.Held != 0 && now >= k.RepeatAt)
        ShowAccents();
    else if (buttons & repeating && IsRepeated(now))
        pressed = buttons & repeating;

    // these open and close the menu together with minus
    if (buttons & (HidNpadButton_ZL | HidNpadButton_ZR))
        pressed &= ~(u64)HidNpadButton_Minus;
    // a touch hides the highlight, then a button only shows it
    if (pressed & (moves | HidNpadButton_A) && !k.HighlightShown)
    {
        k.HighlightShown = true;
        return;
    }
    if (pressed & HidNpadButton_B && !k.Accents.empty())
    {
        HideAccents();
        k.RepeatAt = UINT64_MAX; // or it deletes text while it's still held
        return;
    }
    if (pressed & moves)
    {
        MoveHighlight(((pressed & HidNpadButton_Right) != 0) - ((pressed & HidNpadButton_Left) != 0), 0);
        MoveHighlight(0, ((pressed & HidNpadButton_Down) != 0) - ((pressed & HidNpadButton_Up) != 0));
    }
    Key at;
    if (pressed & HidNpadButton_A && FindKey(k.X, k.Y, &at))
        Do(at);
    for (const Key& key : GetLayout().Keys)
        if (k.Open && pressed & key.Button)
            Do(key);
}

static void UpdateTouch(const InputState& in, u64 now)
{
    auto& k = g_Keyboard;
    const bool pressed = in.Touching && !k.WasTouching, released = !in.Touching && k.WasTouching;
    k.WasTouching = in.Touching;
    Key key;
    // a finger can slide to an accent, or tap it
    if (released && IsAccent(k.TouchedX, k.TouchedY) && FindKey(k.TouchedX, k.TouchedY, &key))
        Do(key);
    if (!in.Touching)
        return;
    k.HighlightShown = false;
    // the space between two keys belongs to both
    const Layout layout = GetLayout();
    const int x = (int)floorf((in.TouchX - layout.GetLeft() + KeySpace / 2) / (KeyWidth + KeySpace));
    const int y = (int)floorf((in.TouchY - layout.GetTop() + KeySpace / 2) / (KeyHeight + KeySpace));
    const bool is_choosing = !k.Accents.empty() && (!pressed || IsAccent(x, y));
    if (pressed || is_choosing)
    {
        k.TouchedX = x;
        k.TouchedY = y;
    }
    if (is_choosing)
        return;
    if (pressed)
    {
        HideAccents();
        k.RepeatAt = now + RepeatDelayNs;
        k.Held = 0;
    }
    const bool is_held = !pressed && x == k.TouchedX && y == k.TouchedY;
    if (is_held && k.Held != 0 && now >= k.RepeatAt)
        ShowAccents();
    else if (FindKey(k.TouchedX, k.TouchedY, &key) && (pressed || (key.Repeats && is_held && IsRepeated(now))))
        Do(key);
}

InputState Keyboard_Update(const InputState& all)
{
    auto& k = g_Keyboard;
    // the windows still show the mouse
    const InputState none = { .Mouse = all.Mouse, .MouseX = all.MouseX, .MouseY = all.MouseY };
    InputState in = all;
    // a click is the same as a touch here
    if (Mouse_Take(in).Left)
    {
        in.Touching = true;
        in.TouchX = all.MouseX;
        in.TouchY = all.MouseY;
    }
    // a field that was disabled in the meantime ignores enter, and it would never open for that one again
    if (const ImGuiContext& g = *ImGui::GetCurrentContext(); !k.Open && k.Field != 0 && g.ActiveId == k.Field && g.InputEventsQueue.empty())
        ImGui::ClearActiveID();
    k.Direction = Ui_GetDirection(in.StickL, k.Direction);
    const u64 buttons = in.Buttons | k.Direction;
    if (k.WaitRelease)
    {
        k.WaitRelease = buttons != 0 || in.Touching;
        k.LastButtons = 0;
        k.WasTouching = false;
        return none;
    }
    if (!k.Open)
        return all;
    const u64 now = NowNs();
    UpdateButtons(buttons, now);
    if (k.Open)
        UpdateTouch(in, now);
    return none;
}

void Keyboard_Close()
{
    if (g_Keyboard.Open)
        ImGui::ClearActiveID();
    g_Keyboard.Open = false;
}

// the field that wants text now, if it was drawn in this frame
static const ImGuiInputTextState* FindField()
{
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (!g.IO.WantTextInput || g.ActiveId == 0 || g.ActiveIdIsAlive != g.ActiveId)
        return nullptr;
    return ImGui::GetInputTextState(g.ActiveId);
}

static void Open(const ImGuiInputTextState& field)
{
    auto& k = g_Keyboard;
    k.Open = k.WaitRelease = true;
    k.Field = field.ID;
    k.Flags = field.Flags;
    k.MaxSize = field.Flags & ImGuiInputTextFlags_CallbackResize ? INT_MAX : field.BufCapacity;
    k.Name.clear();
    k.NameFrames = MaxNameFrames;
    k.Text = field.TextA.Data;
    k.Cursor = (int)k.Text.size();
    k.Selected = field.Flags & ImGuiInputTextFlags_AutoSelectAll && !k.Text.empty();
    k.Held = 0;
    k.Accents.clear();
    SetLetters(IsNumber() ? Letters_Number : Letters_Small, Shift_Off);
    ResetHighlight();
    k.HighlightShown = ImGui::GetCurrentContext()->NavCursorVisible;
}

// imgui doesn't keep the label of a field, but its id stack tool can ask for the one that an id was made from. that takes two
// more frames: one to see how many ids lead to it, and one for the label
static void FindName()
{
    auto& k = g_Keyboard;
    if (k.NameFrames == 0)
        return;
    k.NameFrames--;
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiDebugItemPathQuery& query = g.DebugItemPathQuery;
    if (query.MainID == k.Field && query.Results.Size > 0)
    {
        const ImGuiStackLevelInfo& field = query.Results.back();
        if (field.QuerySuccess)
        {
            const char* label = &query.ResultsDescBuf.Buf[field.DescOffset];
            // most are only hidden because their name is somewhere else, and the keyboard covers that too
            if (strncmp(label, "##", 2) == 0)
                label += strspn(label, "#");
            // several numbers in a row only have an index
            if (field.DataType == ImGuiDataType_String)
                k.Name.assign(label, ImGui::FindRenderedTextEnd(label));
            k.NameFrames = 0;
            return;
        }
        query.Step = query.Results.Size - 1; // not the ids that lead to it
    }
    g.DebugIDStackTool.LastActiveFrame = g.FrameCount;
    g.HoveredId = 0; // or it asks for that one
}

// instead of < and >, there are keys that type those
static void DrawArrow(ImDrawList* list, ImVec2 center, float dir)
{
    const float half = Theme::GetPixelSize();
    const ImVec2 tip = center + ImVec2(10 * dir, 0), head[] = { tip + ImVec2(-7 * dir, -7), tip, tip + ImVec2(-7 * dir, 7) };
    list->AddPolyline(head, IM_COUNTOF(head), Theme::TextColor, 2);
    list->AddRectFilled(center - ImVec2(10, half), center + ImVec2(10, half), Theme::TextColor);
}

static void DrawKey(const Key& key)
{
    const auto& k = g_Keyboard;
    ImDrawList* list = ImGui::GetForegroundDrawList();
    const ImRect rect = GetRect(key);
    const bool is_accent = IsAccent(key.X, key.Y);
    const bool is_main = is_accent || key.Does == Action_Done || (key.Does == Action_Shift && k.Shifted != Shift_Off);
    const bool has_highlight = k.HighlightShown && k.Y == key.Y && k.X >= key.X && k.X < key.X + key.Width;
    const bool is_touched = k.WasTouching && key.Y == k.TouchedY && k.TouchedX >= key.X && k.TouchedX < key.X + key.Width;
    const bool is_blue = is_main && !has_highlight && !is_touched;
    const ImU32 color = is_accent ? Theme::MainActiveColor : is_main ? Theme::MainColor : key.Label != nullptr ? Theme::Detail::PanelColor : Theme::ButtonColor;
    if (has_highlight)
        Theme::Detail::DrawFocus(list, rect, is_touched);
    else
        list->AddRectFilled(rect.Min, rect.Max, is_touched ? Theme::Detail::HeldColor : color, Theme::ControlRadius);

    char letter[5];
    ImTextCharToUtf8(letter, key.Letter);
    const char* label = key.Label != nullptr ? key.Label : letter;
    if (const Letters next = GetNextLetters(); key.Does == Action_Letters)
        label = next == Letters_Symbols ? "#+=" : next == Letters_Number ? "123" : "abc";
    if (key.Does == Action_Shift && k.Shifted == Shift_Locked)
        label = "Caps";
    ImGui::PushFont(nullptr, key.Label != nullptr ? 0 : LetterSize);
    const ImVec2 pos = rect.GetCenter() - ImGui::CalcTextSize(label) * 0.5f;
    if (key.Does == Action_Left || key.Does == Action_Right)
        DrawArrow(list, rect.GetCenter(), key.Does == Action_Left ? -1 : 1);
    else
        list->AddText(ImFloor(pos), !IsEnabled(key) ? DisabledColor : is_blue ? Theme::Detail::MainTextColor : Theme::TextColor, label);
    ImGui::PopFont();
    if (key.Button == 0)
        return;
    const ImU32 button_color = !IsEnabled(key) ? DisabledColor : is_blue ? Theme::Detail::MainIconColor : Theme::DimColor;
    const bool has_icon = Theme::Detail::HasButtonIcon(key.ButtonIcon);
    ImGui::PushFont(nullptr, has_icon ? Theme::SmallTextSize : ButtonSize);
    if (has_icon)
        Theme::Detail::DrawButtonIcon(list, ImVec2(rect.Max.x - 12, rect.Min.y + 12), key.ButtonIcon, button_color);
    else
        list->AddText(ImVec2(rect.Max.x - 14, rect.Min.y + 4), button_color, key.ButtonName);
    ImGui::PopFont();
}

static void DrawText(ImVec2 pos)
{
    const auto& k = g_Keyboard;
    ImDrawList* list = ImGui::GetForegroundDrawList();
    const float width = GetLayout().GetWidth();
    const ImVec2 end = pos + ImVec2(width, TextHeight);
    list->AddRectFilled(pos, end, Theme::Detail::FieldColor, Theme::ControlRadius);
    // or the text would move once the name is there
    if (k.NameFrames != 0)
        return;
    float left = pos.x + Theme::Gap;
    const float y = pos.y + (TextHeight - LetterSize) / 2;
    if (!k.Name.empty())
    {
        const float bottom = ImGui::GetFont()->GetFontBaked(LetterSize)->Ascent - ImGui::GetFontBaked()->Ascent;
        const ImVec2 name_pos(left, ImFloor(y + bottom)), name_size = ImGui::CalcTextSize(k.Name.c_str());
        left += ImMin(name_size.x, ImMin(MaxNameWidth, ImFloor(width * 0.4f)));
        ImGui::PushStyleColor(ImGuiCol_Text, Theme::DimColor);
        ImGui::RenderTextEllipsis(list, name_pos, ImVec2(left, end.y), left, k.Name.c_str(), nullptr, &name_size);
        ImGui::PopStyleColor();
        left += NameSpace;
    }
    std::string text = k.Text;
    int cursor = k.Cursor;
    if (k.Flags & ImGuiInputTextFlags_Password)
    {
        cursor = ImTextCountCharsFromUtf8(text.c_str(), text.c_str() + cursor);
        text.assign(ImTextCountCharsFromUtf8(text.c_str(), nullptr), '*');
    }
    ImGui::PushFont(nullptr, LetterSize);
    const float before = ImGui::CalcTextSize(text.c_str(), text.c_str() + cursor).x;
    // keeps the cursor in view
    const float x = ImFloor(left - ImMax(before - (end.x - Theme::Gap - left), 0.0f));
    list->PushClipRect(ImVec2(left - Theme::Gap / 2, pos.y), ImVec2(end.x - Theme::Gap / 2, end.y), true);
    if (k.Selected)
        list->AddRectFilled(ImVec2(x - 2, y - 2), ImVec2(x + before + 2, y + LetterSize + 2), Theme::MainColor, 4);
    list->AddText(ImVec2(x, y), k.Selected ? Theme::Detail::MainTextColor : Theme::TextColor, text.c_str());
    // in the space between two letters, on whole pixels
    const float pixel = Theme::GetPixelSize(), cursor_x = (ImFloor((x + before) / pixel) - 1) * pixel;
    if (!k.Selected)
        list->AddRectFilled(ImVec2(cursor_x, y), ImVec2(cursor_x + 2, y + LetterSize), Theme::AccentColor);
    list->PopClipRect();
    ImGui::PopFont();
}

void Keyboard_Draw()
{
    auto& k = g_Keyboard;
    const ImGuiInputTextState* field = FindField();
    if (field == nullptr || (k.Open && field->ID != k.Field))
    {
        k.WaitRelease |= k.Open;
        k.Open = false;
        k.Field = 0;
    }
    // a finger can still move the cursor in the field. enter for more lines isn't there
    if (field != nullptr && field->ID != k.Field && !ImGui::GetIO().MouseDown[0] && (field->Flags & ImGuiInputTextFlags_Multiline) == 0)
        Open(*field);
    if (!k.Open)
        return;
    FindName();

    Theme::Push();
    ImDrawList* list = ImGui::GetForegroundDrawList();
    const Layout layout = GetLayout();
    const ImVec2 start(layout.GetLeft(), layout.GetTop()), text_pos = start - ImVec2(0, KeySpace + TextHeight), pos = text_pos - ImVec2(Padding, Padding);
    const ImVec2 end = start + ImVec2(layout.GetWidth() + Padding, layout.GetHeight() + Padding);
    Theme::Detail::DrawShadow(list, ImRect(pos, end), Theme::Detail::WindowRadius);
    list->AddRectFilled(pos, end, Theme::Detail::MenuColor, Theme::Detail::WindowRadius);
    list->AddRect(pos, end, Theme::Detail::EdgeColor, Theme::Detail::WindowRadius, 2 * Theme::GetPixelSize());
    DrawText(text_pos);
    Key key;
    for (int y = 0; y < layout.Rows; y++)
        for (int x = 0; x < layout.Columns; x += key.Width)
        {
            FindKey(x, y, &key);
            DrawKey(key);
        }
    Theme::Pop();
}
