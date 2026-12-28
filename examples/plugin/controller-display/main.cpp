// a controller on screen that shows which buttons and sticks are used, for example for a stream

#define IMGUI_DEFINE_MATH_OPERATORS
#include "imgui.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <cmath>
#include <stdio.h>

static constexpr ImU32 BodyColor = IM_COL32(27, 28, 32, 255), WellColor = IM_COL32(12, 13, 15, 255), NameColor = IM_COL32(217, 219, 224, 255);
static constexpr ImU32 UpColor = IM_COL32(58, 60, 68, 255), DownColor = IM_COL32(240, 241, 244, 255);
static constexpr int Segments = 16; // for each curve. imgui uses fewer, which shows at this size

// it looks like the switch 2 pro controller. all positions are from its middle. these are the curves of its right half, clockwise. the top and
// the bottom are straight between the halves
static constexpr ImVec2 Body[] = { { 24, -74 }, { 34, -74 }, { 37, -81 }, { 48, -81 }, { 67, -81 }, { 84, -75 }, { 95, -66 }, { 105, -58 }, { 109, -48 }, { 112, -32 },
                                   { 118, -2 }, { 130, 50 }, { 130, 81 }, { 130, 98 }, { 119, 108 }, { 106, 108 }, { 91, 108 }, { 83, 88 }, { 75, 72 },
                                   { 69, 59 }, { 66, 54 }, { 57, 54 } };
// round, or longer by Side in both directions
static constexpr struct { u64 Button; ImVec2 Pos, Side; float Radius; const char* Name; float NameSize; } Buttons[] =
{
    { HidNpadButton_ZL, { -83, -60.5f }, { 7.4f, -3 }, 6.5f, "ZL", 10.5f }, { HidNpadButton_L, { -50, -69 }, { 7.9f, -0.8f }, 6.5f, "L", 10.5f },
    { HidNpadButton_R, { 50, -69 }, { 7.9f, 0.8f }, 6.5f, "R", 10.5f }, { HidNpadButton_ZR, { 83, -60.5f }, { 7.4f, 3 }, 6.5f, "ZR", 10.5f },
    { HidNpadButton_Minus, { -32, -42 }, {}, 6.5f, "-", 15 }, { HidNpadButton_Plus, { 32, -42 }, {}, 6.5f, "+", 15 },
    { HidNpadButton_X, { 68, -40 }, {}, 10.5f, "X", 17 }, { HidNpadButton_Y, { 47, -21 }, {}, 10.5f, "Y", 17 },
    { HidNpadButton_A, { 89, -21 }, {}, 10.5f, "A", 17 }, { HidNpadButton_B, { 68, -2 }, {}, 10.5f, "B", 17 },
};
// doesn't light up, because the buttons of a pad don't include it
static constexpr ImVec2 Chat = { 0, 35 };
static constexpr ImVec2 DPad = { -38, 16 };
static constexpr struct { u64 Button; ImVec2 Pos; } Arms[] =
{
    { HidNpadButton_Up, { 0, -13 } }, { HidNpadButton_Left, { -13, 0 } }, { HidNpadButton_Right, { 13, 0 } }, { HidNpadButton_Down, { 0, 13 } },
};
static constexpr struct { u64 Button; ImVec2 Pos; } Sticks[] = { { HidNpadButton_StickL, { -71, -21 } }, { HidNpadButton_StickR, { 32, 16 } } };

static PadState g_Pad;
static bool     g_CanSave; // the settings could be read
static bool     g_HasSaveFailed;

static void LoadSettings()
{
    char text[64];
    int is_shown;
    g_CanSave = Overlay_LoadSettings(text, sizeof(text));
    if (g_CanSave && sscanf(text, "shown = %d", &is_shown) == 1)
        Overlay_SetHudShown(is_shown != 0);
}

// only if it's shown
static bool StartReading()
{
    static bool was_started;
    static Result rc;
    if (was_started)
        return R_SUCCEEDED(rc);
    was_started = true;
    rc = hidInitialize();
    if (R_FAILED(rc))
    {
        Overlay_Log("can't read controllers: 0x%x", rc);
        return false;
    }
    // kaihen and all plugins share this setting. with less than this, kaihen misses buttons
    padConfigureInput(8, HidNpadStyleSet_NpadStandard | HidNpadStyleTag_NpadSystemExt);
    padInitializeDefault(&g_Pad);
    return true;
}

static void DrawBody(ImDrawList* list, ImVec2 middle)
{
    constexpr int Last = IM_COUNTOF(Body) - 1;
    const auto right = [&](int i) { return middle + Body[i]; };
    const auto left = [&](int i) { return middle + Body[i] * ImVec2(-1, 1); };
    list->PathLineTo(right(0));
    for (int i = 1; i < Last; i += 3)
        list->PathBezierCubicCurveTo(right(i), right(i + 1), right(i + 2), Segments);
    list->PathLineTo(left(Last));
    for (int i = Last - 1; i > 0; i -= 3)
        list->PathBezierCubicCurveTo(left(i), left(i - 1), left(i - 2), Segments);
    list->PathFillConcave(BodyColor);
}

static void DrawName(ImDrawList* list, ImVec2 center, float size, const char* name, ImU32 color)
{
    // centers the letter and not its line, on a pixel of the screen. rounded up, because its top pixels are often faint
    ImGui::PushFont(nullptr, size);
    const float scale = ImGui::GetIO().DisplayFramebufferScale.y;
    const float width = ImGui::CalcTextSize(name).x; // first, because a letter that is new to the font moves the others in memory
    const ImFontGlyph* glyph = ImGui::GetFontBaked()->FindGlyph(name[0]);
    const ImVec2 pos = center - ImVec2(width, glyph->Y0 + glyph->Y1) / 2;
    list->PushDrawFlag(ImDrawFlags_TextNoPixelSnap, true);
    list->AddText(ImVec2(std::round(pos.x * scale), std::floor(pos.y * scale)) / scale, color, name);
    list->PopDrawFlag();
    ImGui::PopFont();
}

static void DrawButton(ImDrawList* list, ImVec2 center, ImVec2 side, float radius, const char* name, float name_size, bool is_down)
{
    const float angle = std::atan2(side.y, side.x), quarter = M_PI / 2;
    list->PathArcTo(center - side, radius, angle + quarter, angle + quarter * 3, Segments);
    list->PathArcTo(center + side, radius, angle - quarter, angle + quarter, Segments);
    list->PathFillConvex(is_down ? DownColor : UpColor);
    DrawName(list, center, name_size, name, is_down ? BodyColor : NameColor);
}

static void DrawController()
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 middle = ImGui::GetCursorScreenPos() + ImVec2(130, 81);
    const u64 buttons = padGetButtons(&g_Pad);

    DrawBody(list, middle);
    for (const auto& button : Buttons)
        DrawButton(list, middle + button.Pos, button.Side, button.Radius, button.Name, button.NameSize, buttons & button.Button);

    const auto draw_box = [&](ImVec2 center, ImVec2 half_size, ImU32 color) { list->AddRectFilled(center - half_size, center + half_size, color, 2); };
    draw_box(middle + Chat, ImVec2(6, 6), UpColor);
    DrawName(list, middle + Chat, 10.5f, "C", NameColor);
    draw_box(middle + DPad, ImVec2(6.5f, 19.5f), UpColor);
    draw_box(middle + DPad, ImVec2(19.5f, 6.5f), UpColor);
    for (const auto& arm : Arms)
        if (buttons & arm.Button)
            draw_box(middle + DPad + arm.Pos, ImVec2(6.5f, 6.5f), DownColor);

    for (int i = 0; i < 2; i++)
    {
        const HidAnalogStickState pos = padGetStickPos(&g_Pad, i);
        const ImVec2 center = middle + Sticks[i].Pos;
        list->AddCircleFilled(center, 22, WellColor, Segments * 2);
        list->AddCircleFilled(center + ImVec2(pos.x, -pos.y) * (7.0f / JOYSTICK_MAX), 15, buttons & Sticks[i].Button ? DownColor : UpColor,
                              Segments * 2);
    }
    ImGui::Dummy(ImVec2(260, 189));
}

static void DrawHud()
{
    if (!Overlay_IsHudShown() || !StartReading())
        return;
    padUpdate(&g_Pad);
    ImGui::SetNextWindowPos(ImVec2(16, ImGui::GetIO().DisplaySize.y - 16), 0, ImVec2(0, 1));
    ImGui::Begin("Controller hud", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing |
                                            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
    DrawController();
    ImGui::End();
}

static void DrawMenu()
{
    Theme::BeginWindow("Controller Display");
    static constexpr float width = 440; // the path of the log fits into one line
    bool is_shown = Overlay_IsHudShown();
    if (Theme::Settings(width).Switch("Show the controller", &is_shown))
    {
        Overlay_SetHudShown(is_shown);
        g_HasSaveFailed = !Overlay_SaveSettings(is_shown ? "shown = 1\n" : "shown = 0\n");
    }
    if (!g_CanSave || g_HasSaveFailed)
        Theme::TextWrapped(Theme::ErrorColor, width, g_CanSave ? "Can't save that, see /logs/nx2-imgui-controller-display.log" : "Can't read the settings, so changes aren't saved");
    if (Theme::IsBackPressed())
        Overlay_GoBack();
    Theme::EndWindow();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-controller-display";
    info.Title = "Controller Display";
    info.OnDrawMenu = DrawMenu;
    info.OnDrawHud = DrawHud;
    info.HudIntervalMs = 33; // the overlay doesn't ask more often
    info.OnStart = LoadSettings;
    return Overlay_Run(info);
}
