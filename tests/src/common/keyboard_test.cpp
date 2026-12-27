// types on the keyboard, with a plugin that has text fields

#define IMGUI_DEFINE_MATH_OPERATORS
#include "../../check.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "list_search.h"
#include "log.h"
#include "nx2-imgui/theme.h"
#include "ui.h"
#include <set>
#include <string.h>
#include <string>
#include <utility>

static u64 g_Ns = 1000000000;
u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
void Overlay_Log(const char*, ...) {}

static struct
{
    char Name[16], Password[64], Port[8], Hex[8], Small[4], Many[32];
    int  Number, Pair[2], Presses, Finished;
    float Float;
    bool HidesName, IsPair, DisablesName, ShowsPopup, InPopup;
    const char* Label = "name";
} g_Plugin;

static void DrawMenu()
{
    auto& p = g_Plugin;
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(1280, 720));
    ImGui::Begin("test", nullptr, ImGuiWindowFlags_NoDecoration);
    ImGui::BeginDisabled(p.DisablesName);
    if (p.IsPair)
        ImGui::InputInt2("pair", p.Pair);
    else if (!p.HidesName)
        ImGui::InputText(p.Label, p.Name, sizeof(p.Name));
    ImGui::EndDisabled();
    p.Finished += ImGui::InputText("password", p.Password, sizeof(p.Password), ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::InputText("port", p.Port, sizeof(p.Port), ImGuiInputTextFlags_CharsDecimal);
    ImGui::InputText("hex", p.Hex, sizeof(p.Hex), ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase);
    ImGui::InputInt("number", &p.Number, 0);
    ImGui::InputInt("integer", &p.Number, 0, 0, ImGuiInputTextFlags_CharsDecimal);
    ImGui::InputFloat("float", &p.Float, 0, 0, "%g", ImGuiInputTextFlags_CharsScientific);
    ImGui::InputTextMultiline("many", p.Many, sizeof(p.Many), ImVec2(200, 60));
    if (std::exchange(p.ShowsPopup, false))
        ImGui::OpenPopup("popup");
    p.InPopup = ImGui::BeginPopup("popup");
    if (p.InPopup)
    {
        ImGui::InputText("small", p.Small, sizeof(p.Small));
        ImGui::EndPopup();
    }
    // what is below the keyboard
    ImGui::SetCursorPos(ImVec2(0, 300));
    p.Presses += ImGui::Button("below", ImVec2(1280, 420));
    ImGui::End();
}

static void Frame(const InputState& in)
{
    g_Ns += 16666667;
    Ui_Draw(in, { .Width = 1920, .Height = 1080 }, DrawMenu);
}

static void Wait(int frames = 5)
{
    while (frames-- > 0)
        Frame({});
}

static void Hold(u64 buttons, int frames)
{
    while (frames-- > 0)
        Frame({ .Buttons = buttons });
}

static void Press(u64 buttons)
{
    Hold(buttons, 3);
    Wait();
}

static void Tap(ImVec2 pos, int frames = 3)
{
    while (frames-- > 0)
        Frame({ .Touching = true, .TouchX = pos.x, .TouchY = pos.y });
    Wait();
}

static void Click(ImVec2 pos)
{
    for (int i = 0; i < 6; i++)
        Frame({ .Buttons = i < 3 ? (u64)HidNpadButton_ZR : 0, .Mouse = MouseSide_Right, .MouseX = pos.x, .MouseY = pos.y });
}

static ImVec2 GetKeyPos(int x, int y) { return ImVec2(138 + x * 92 + 42, 364 + y * 68 + 30); }
static void TapKey(int x, int y) { Tap(GetKeyPos(x, y)); }

static constexpr int HoldFrames = 30;

// holds a letter, and lifts the finger from the accent at the given place
static void SlideKey(int x, int y, int accent_x)
{
    const ImVec2 key = GetKeyPos(x, y);
    for (int i = 0; i < HoldFrames; i++)
        Frame({ .Touching = true, .TouchX = key.x, .TouchY = key.y });
    TapKey(accent_x, y - 1);
}

static constexpr int DeleteX = 10, ShiftX = 0, SymbolsX = 1, SpaceX = 4, CancelX = 7, DoneX = 9;

// only letters without shift
static void Type(const char* text)
{
    static constexpr const char* rows[] = { "1234567890", "qwertyuiop", "asdfghjkl'", "zxcvbnm,.-_" };
    for (; *text != 0; text++)
        for (int y = 0; y < 4; y++)
            if (const char* key = strchr(rows[y], *text))
                TapKey(key - rows[y], y);
}

// the ones for numbers. their rows are the same, but those for hex have one more column
static ImVec2 GetPadPos(int x, int y, int columns = 5) { return ImVec2(640 - (columns * 92 - 8) / 2.0f + x * 92 + 42, 432 + y * 68 + 30); }
static void TapPad(int x, int y, int columns = 5) { Tap(GetPadPos(x, y, columns)); }

static constexpr int HexColumns = 6, PadMoreX = 3, PadLastX = 4, PadCancelX = 2;

static void TypeNumber(const char* text, int columns = 5)
{
    static constexpr const char* decimal[] = { "789-", "456.", "123", "0" };
    static constexpr const char* hex[] = { "789ab", "456cd", "123ef", "0" };
    for (; *text != 0; text++)
        for (int y = 0; y < 4; y++)
            if (const char* row = columns == HexColumns ? hex[y] : decimal[y]; const char* key = strchr(row, *text))
                TapPad(key - row, y, columns);
}
static void FinishNumber(int columns = 5) { TapPad(columns - 1, 3, columns); }

static bool IsOpen() { return ImGui::GetForegroundDrawList()->VtxBuffer.Size > 0; }

static void TapField(int index)
{
    const float height = ImGui::GetFrameHeightWithSpacing();
    Tap(ImVec2(100, ImGui::GetStyle().WindowPadding.y + index * height + 10));
}

// the field has the focus, and nothing is open
static void Reset()
{
    if (IsOpen())
        Press(HidNpadButton_Minus);
    g_Plugin = {};
    Wait();
}

static void CheckTouch()
{
    auto& p = g_Plugin;
    Reset();
    Check(!IsOpen(), "closed without a field");
    TapField(0);
    Check(IsOpen(), "a tap on a field opens it");
    Type("james2");
    TapKey(DeleteX, 0);
    Check(p.Name[0] == 0, "the text comes at the end");
    TapKey(DoneX, 4);
    Check(!IsOpen() && strcmp(p.Name, "james") == 0, "ok writes the text");
    Check(p.Presses == 0, "nothing below the keyboard is pressed");

    TapField(0);
    Type("x");
    TapKey(CancelX, 4);
    Check(!IsOpen() && strcmp(p.Name, "james") == 0, "cancel keeps the old text");
    TapField(0);
    Tap(GetKeyPos(DeleteX, 0), 60);
    Type("a");
    TapKey(DoneX, 4);
    Check(strcmp(p.Name, "a") == 0, "holding delete repeats it");
    TapField(0);
    TapKey(DeleteX, 0);
    TapKey(DoneX, 4);
    Check(p.Name[0] == 0, "an empty text");
    Check(p.Presses == 0, "still nothing below is pressed");
}

static void CheckKeys()
{
    auto& p = g_Plugin;
    std::set<char> typed;
    // each layer in parts, because the field is short
    for (int layer = 0; layer < 3; layer++)
        for (int y = 0; y < 4; y++)
        {
            Reset();
            TapField(1);
            for (int x = 0; x < (y == 3 ? 11 : 10); x++)
            {
                if (layer == 1)
                    TapKey(ShiftX, 4);
                else if (layer == 2 && x == 0)
                    TapKey(SymbolsX, 4);
                TapKey(x, y);
            }
            TapKey(SpaceX, 4);
            TapKey(DoneX, 4);
            typed.insert(p.Password, p.Password + strlen(p.Password));
        }
    bool has_all = true;
    for (char c = ' '; c < 127; c++)
        has_all &= typed.count(c) == 1;
    Check(has_all, "every ascii character has a key");

    Reset();
    TapField(0);
    TapKey(ShiftX, 4);
    Type("ab");
    TapKey(ShiftX, 4);
    TapKey(ShiftX, 4);
    Type("cd");
    TapKey(ShiftX, 4);
    Type("e");
    TapKey(DoneX, 4);
    Check(strcmp(p.Name, "AbCDe") == 0, "shift once, twice and off");
}

static void CheckController()
{
    auto& p = g_Plugin;
    Reset();
    TapField(0);
    TapKey(CancelX, 4);
    Press(HidNpadButton_Down); // only shows the highlight
    Press(HidNpadButton_Down);
    Hold(HidNpadButton_A, 60);
    Wait();
    Check(IsOpen(), "a opens it");
    Press(HidNpadButton_A);
    Press(HidNpadButton_Right);
    Press(HidNpadButton_X);
    Press(HidNpadButton_A);
    Press(HidNpadButton_Y);
    Press(HidNpadButton_L);
    Press(HidNpadButton_B);
    Press(HidNpadButton_R);
    Press(HidNpadButton_A);
    Check(p.Finished == 0, "enter only comes at the end");
    Press(HidNpadButton_Plus);
    Check(!IsOpen() && strcmp(p.Password, "w e") == 0 && p.Finished == 1, "all buttons");

    Press(HidNpadButton_A);
    Check(IsOpen(), "a opens it again");
    Press(HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Minus);
    Check(IsOpen(), "the buttons that close the menu don't cancel");
    Hold(HidNpadButton_B, 60);
    Press(HidNpadButton_Minus);
    Check(!IsOpen() && strcmp(p.Password, "w e") == 0, "minus cancels");

    // from w to ok with the stick
    Press(HidNpadButton_A);
    for (int i = 0; i < 2; i++)
    {
        Frame({ .StickL = { 0, JOYSTICK_MAX } });
        Wait();
    }
    Press(HidNpadButton_Left);
    Press(HidNpadButton_Left);
    Hold(HidNpadButton_A, 60);
    Wait();
    Check(!IsOpen() && p.Finished == 2, "a on ok closes it and doesn't open it again");
}

static void CheckAccents()
{
    auto& p = g_Plugin;
    // each letter that latin-1 adds to ascii
    std::set<std::string> typed;
    for (const bool shift : { false, true })
        for (int y = 1; y < 4; y++)
            for (int x = 0; x < (y == 1 ? 10 : y == 2 ? 9 : 7); x++)
                for (int accent_x = 0; accent_x < 10; accent_x++)
                {
                    Reset();
                    TapField(0);
                    if (shift)
                        TapKey(ShiftX, 4);
                    SlideKey(x, y, accent_x);
                    TapKey(DoneX, 4);
                    typed.insert(p.Name);
                }
    std::string missing;
    for (int c = 0xC0; c < 0x100; c++)
        if (const char letter[] = { (char)(0xC0 | c >> 6), (char)(0x80 | (c & 0x3F)), 0 }; c != 0xD7 && c != 0xF7 && typed.count(letter) == 0)
            missing += letter;
    Check(missing.empty(), "every accented letter has a place");
    Check(typed.count("ą") == 0 && typed.count("a") == 1, "not those that the font doesn't have");

    Reset();
    TapField(0);
    Type("a");
    Tap(GetKeyPos(2, 1), HoldFrames);
    Check(IsOpen(), "the accents stay when the finger is lifted from the letter");
    TapKey(3, 0);
    Tap(GetKeyPos(2, 1), HoldFrames);
    Type("t");
    Tap(GetKeyPos(2, 1), HoldFrames);
    TapKey(DeleteX, 0);
    TapKey(3, 0);
    TapKey(DoneX, 4);
    Check(strcmp(p.Name, "aèet4") == 0, "a tap on an accent takes it, one on another key hides them");

    Reset();
    strcpy(p.Name, "xy");
    TapField(0);
    Press(HidNpadButton_Right); // only shows the highlight
    Press(HidNpadButton_L);
    Press(HidNpadButton_Right);
    Press(HidNpadButton_X);
    Hold(HidNpadButton_A, HoldFrames);
    Wait();
    Press(HidNpadButton_Left);
    Press(HidNpadButton_Up);
    Press(HidNpadButton_A);
    Press(HidNpadButton_A);
    Hold(HidNpadButton_A, HoldFrames);
    Hold(HidNpadButton_B, 60);
    Wait();
    Hold(HidNpadButton_A, HoldFrames);
    Press(HidNpadButton_Y);
    Press(HidNpadButton_Plus);
    Check(strcmp(p.Name, "xËeee y") == 0, "accents with a controller, and b only hides them");

    TapField(0);
    Press(HidNpadButton_Right);
    Press(HidNpadButton_Right);
    Frame({ .Buttons = HidNpadButton_A | HidNpadButton_L });
    Hold(HidNpadButton_A, HoldFrames);
    Wait();
    Press(HidNpadButton_A);
    Press(HidNpadButton_Plus);
    Check(strcmp(p.Name, "xËeee yee") == 0, "no accents once the cursor is elsewhere");

    Reset();
    TapField(3);
    Tap(GetPadPos(3, 0, HexColumns), HoldFrames);
    FinishNumber(HexColumns);
    Check(strcmp(p.Hex, "A") == 0, "no accents in a field for hex");
    p.ShowsPopup = true;
    Wait();
    Tap(ImGui::GetCurrentContext()->NavWindow->Pos + ImVec2(30, 20));
    Type("b");
    SlideKey(2, 1, 2);
    SlideKey(2, 1, 2);
    TapKey(DoneX, 4);
    Check(strcmp(p.Small, "bé") == 0, "an accented letter fills the field");
    Tap(ImGui::GetCurrentContext()->NavWindow->Pos + ImVec2(30, 20));
    TapKey(DeleteX, 0);
    Type("c");
    SlideKey(2, 1, 2);
    TapKey(DoneX, 4);
    Check(strcmp(p.Small, "bce") == 0, "no accents when they don't fit");
    TapField(0); // closes the popup
}

static void CheckFields()
{
    auto& p = g_Plugin;
    Reset();
    TapField(7);
    Check(!IsOpen(), "not for more than one line");

    Reset();
    strcpy(p.Small, "é");
    p.ShowsPopup = true;
    Wait();
    Tap(ImGui::GetCurrentContext()->NavWindow->Pos + ImVec2(30, 20));
    Check(IsOpen() && p.InPopup, "a field in a popup");
    Type("ab");
    TapKey(DoneX, 4);
    Check(strcmp(p.Small, "éa") == 0 && p.InPopup, "stops when the field is full, and the popup stays open");
    TapField(0);
    Reset();
    strcpy(p.Name, "aé");
    TapField(0);
    TapKey(DeleteX, 0);
    TapKey(DoneX, 4);
    Check(strcmp(p.Name, "a") == 0, "deletes whole characters");
    strcpy(p.Name, "a\U0001F600\uE0E0z");
    TapField(0);
    Type("b");
    TapKey(DoneX, 4);
    Check(strcmp(p.Name, "a\U0001F600\uE0E0zb") == 0, "keeps characters that can't be typed");
    Press(HidNpadButton_A); // only shows the highlight
    Press(HidNpadButton_A);
    Press(HidNpadButton_L);
    Press(HidNpadButton_L);
    Press(HidNpadButton_B);
    Press(HidNpadButton_Plus);
    Check(strcmp(p.Name, "a\U0001F600zb") == 0, "deletes one in the middle");
}

static void CheckNumbers()
{
    auto& p = g_Plugin;
    Reset();
    TapField(3);
    TypeNumber("f0a", HexColumns);
    FinishNumber(HexColumns);
    Check(strcmp(p.Hex, "F0A") == 0, "a field for hex in capitals");
    std::string typed;
    for (const char c : std::string("0123456789abcdef"))
    {
        TapField(3);
        for (int i = 0; i < 4; i++)
            TapPad(HexColumns - 1, 0, HexColumns);
        TypeNumber(std::string(1, c).c_str(), HexColumns);
        FinishNumber(HexColumns);
        typed += p.Hex;
    }
    Check(typed == "0123456789ABCDEF", "every digit of hex has a key");

    p.Number = 21;
    TapField(5);
    TypeNumber("-50.");
    TapPad(PadLastX, 0);
    FinishNumber();
    Check(p.Number == -50, "what is typed replaces an old number");
    TapField(5);
    TapPad(PadLastX, 2);
    TypeNumber("7");
    FinishNumber();
    Check(p.Number == -507, "but not after the cursor was moved to the end");
    TapField(5);
    TapPad(PadLastX, 1);
    TapPad(PadLastX, 2);
    TapPad(PadLastX, 0);
    FinishNumber();
    Check(p.Number == 507, "or to the start");
    TapField(5);
    TapPad(PadLastX, 0);
    TypeNumber("8");
    FinishNumber();
    Check(p.Number == 8, "delete removes all of the old number");
    TapField(5);
    TypeNumber("9");
    TapPad(PadCancelX, 3);
    Check(!IsOpen() && p.Number == 8, "cancel keeps it");
    TapField(5);
    FinishNumber();
    Check(p.Number == 8, "and so does ok when nothing was typed");
    TapField(6);
    TypeNumber("1.5");
    TapPad(PadMoreX, 2);
    Type("e3");
    TapKey(DoneX, 4);
    Check(p.Float == 1500, "an exponent");

    // imgui doesn't say what a field without a filter takes
    TapField(4);
    TypeNumber("4");
    TapPad(PadMoreX, 2);
    Type("2a");
    TapKey(SymbolsX, 4);
    TapKey(SymbolsX, 4);
    TypeNumber("6");
    FinishNumber();
    Check(p.Number == 42, "letters and symbols are on other pages, and the last one goes back to the digits");
    // text that isn't one number
    TapField(2);
    TypeNumber("24");
    TapPad(PadMoreX, 2);
    TapKey(3, 1); // $
    TapKey(0, 3); // /
    TapKey(SymbolsX, 4);
    TypeNumber("12");
    FinishNumber();
    Check(strcmp(p.Port, "24/12") == 0, "the other characters that a field for decimals takes");

    // from 5 to the wide 0, around the sides, and to e
    Reset();
    TapField(3);
    Press(HidNpadButton_Down); // only shows the highlight
    Press(HidNpadButton_A);
    Press(HidNpadButton_Down);
    Press(HidNpadButton_Down);
    Press(HidNpadButton_A);
    Press(HidNpadButton_Left);
    Press(HidNpadButton_Right);
    Press(HidNpadButton_A);
    Press(HidNpadButton_Up);
    Press(HidNpadButton_Left);
    Press(HidNpadButton_Left);
    Press(HidNpadButton_Left);
    Press(HidNpadButton_A);
    Press(HidNpadButton_X);
    Press(HidNpadButton_Y);
    Press(HidNpadButton_Plus);
    Check(strcmp(p.Hex, "500E") == 0, "hex with a controller");
    TapField(4);
    Press(HidNpadButton_Down); // only shows the highlight
    Press(HidNpadButton_Down);
    Press(HidNpadButton_Right);
    Press(HidNpadButton_Right);
    Press(HidNpadButton_A);
    Press(HidNpadButton_Up);
    Press(HidNpadButton_A);
    Press(HidNpadButton_Plus);
    Check(!IsOpen() && p.Number == 2, "the page with letters with a controller");
    Reset();
}

// what is in the bar above the keys, in the given color
static std::pair<int, ImRect> GetLetters(ImU32 color, float bottom)
{
    int count = 0;
    ImRect rect(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
    for (const ImDrawVert& vtx : ImGui::GetForegroundDrawList()->VtxBuffer)
        if (vtx.col == color && vtx.pos.y < bottom)
        {
            count++;
            rect.Add(vtx.pos);
        }
    return { count / 4, rect };
}

static void CheckNames()
{
    auto& p = g_Plugin;
    const float bottom = GetKeyPos(0, 0).y - 30;
    const auto count_letters = [=](int field) { TapField(field); return GetLetters(DimColor, bottom).first; };
    Reset();
    Check(count_letters(0) == 4, "the name of a field");
    Reset();
    TapField(4);
    Check(GetLetters(DimColor, GetPadPos(0, 0).y - 30).first == 6, "the name of a number");
    Reset();
    p.Label = "##User name###id";
    Check(count_letters(0) == 8, "a hidden name");
    Reset();
    p.Label = "##";
    strcpy(p.Name, "xyz");
    Check(count_letters(0) == 0 && GetLetters(IM_COL32_WHITE, bottom).first == 3, "a field without a name");
    Reset();
    p.IsPair = true;
    Check(count_letters(0) == 0 && IsOpen(), "one of two numbers has no name");
    Reset();
    p.Label = "a name that is much too long to fit next to the text";
    strcpy(p.Name, "xyz");
    TapField(0);
    const ImRect name = GetLetters(DimColor, bottom).second, text = GetLetters(IM_COL32_WHITE, bottom).second;
    Check(name.GetWidth() <= 300 && name.Max.x < text.Min.x, "a long name leaves space for the text");
    Reset();
}

static void CheckGone()
{
    auto& p = g_Plugin;
    Reset();
    TapField(0);
    Type("a");
    const ImVec2 key = GetKeyPos(5, 2);
    Frame({ .Touching = true, .TouchX = key.x, .TouchY = key.y });
    p.HidesName = true;
    Tap(key);
    Check(!IsOpen() && p.Presses == 0, "closes when the field is gone, and the finger presses nothing below");
    Reset();
    TapField(0);
    Type("a");
    p.DisablesName = true;
    TapKey(DoneX, 4);
    p.DisablesName = false;
    TapField(0);
    Check(IsOpen(), "opens again after the field was disabled");
    Reset();
    TapField(0);
    Type("a");
    Ui_Reopen();
    Wait();
    Check(!IsOpen() && p.Name[0] == 0, "closing the menu cancels");
    TapField(0);
    Check(IsOpen(), "opens again after that");
}

// the names of cheats come from files that can have any encoding
static void CheckSearch()
{
    static constexpr ListSearch search = { "illimit" };
    Check(ListSearch_Matches(search, "Énergie ILLIMITÉE") && !ListSearch_Matches(search, "Énergie"), "a search finds large letters and accents");
    std::string name = "Vies illimit\xE9";
    // what is in the memory behind it isn't part of the name
    name += '\0';
    name += "x illimit";
    static constexpr ListSearch behind = { "x" };
    Check(ListSearch_Matches(search, name) && !ListSearch_Matches(behind, name), "and also if the last letter is cut off");
}

// a font with the console's icons, all of them look like an O
static void AddIcons()
{
    static ImFontLoader loader = *ImFontAtlasGetFontLoaderForStbTruetype();
    static const auto find = loader.FontSrcGetGlyphIndexFromCodepoint;
    loader.FontSrcGetGlyphIndexFromCodepoint = [](ImFontAtlas* fonts, ImFontConfig* font, ImWchar c) { return c >= 0xE0E0 && c <= 0xE0F0 ? find(fonts, font, 'O') : 0; };
    ImFontConfig config;
    config.MergeMode = true;
    config.FontLoader = &loader;
    ImGui::GetIO().Fonts->AddFontDefaultVector(&config);
}

// a letter is loaded once it's drawn
static std::set<ImWchar> GetDrawn(float size, const std::set<ImWchar>& letters)
{
    std::set<ImWchar> drawn;
    for (const ImWchar letter : letters)
        if (ImGui::GetFont()->GetFontBaked(size)->IsGlyphLoaded(letter))
            drawn.insert(letter);
    return drawn;
}

static void CheckIcons()
{
    const std::set<ImWchar> names = { 'B', 'L', 'R', 'X', 'Y', '-', '+' }, icons = { 0xE0E1, 0xE0E2, 0xE0E3, 0xE0E4, 0xE0E5, 0xE0EF, 0xE0F0 };
    const float name_size = 14, icon_size = 16;
    Reset();
    TapField(0);
    Check(IsOpen() && GetDrawn(name_size, names) == names, "shows the names of the buttons without the console's fonts");
    AddIcons();
    Wait();
    Check(GetDrawn(icon_size, icons) == icons && GetDrawn(name_size, names).empty(), "and their icons with them");
}

static void CheckMouse()
{
    auto& p = g_Plugin;
    Reset();
    Click(ImVec2(100, ImGui::GetStyle().WindowPadding.y + 10));
    Click(GetKeyPos(0, 1));
    Check(ImGui::GetIO().MouseDrawCursor, "the pointer stays while the keyboard is open");
    Click(GetKeyPos(1, 1));
    Click(GetKeyPos(DoneX, 4));
    Wait();
    Check(!IsOpen() && strcmp(p.Name, "qw") == 0 && p.Presses == 0, "clicks open the keyboard and type on it");
}

int main()
{
    Ui_Init();
    Wait();
    CheckTouch();
    CheckKeys();
    CheckController();
    CheckAccents();
    CheckFields();
    CheckNumbers();
    CheckNames();
    CheckGone();
    CheckSearch();
    CheckIcons();
    CheckMouse();
    return CheckResult();
}
