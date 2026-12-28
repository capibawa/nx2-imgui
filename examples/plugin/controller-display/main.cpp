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

// all positions are from the middle of the controller. these are the curves of its right half, clockwise from the top to the middle of the bottom
static constexpr ImVec2 Body[] = { { 66, -77 }, { 98, -77 }, { 112, -65 }, { 117, -39 }, { 122, -13 }, { 130, 18 }, { 130, 50 }, { 130, 84 },
                                   { 116, 108 }, { 98, 108 }, { 82, 108 }, { 77, 90 }, { 66, 73 }, { 55, 56 }, { 32, 51.5f }, { 0, 51.5f } };
// wider than high, or round
static constexpr struct { u64 Button; ImVec2 Pos, HalfSize; const char* Name; } Buttons[] =
{
    { HidNpadButton_ZL, { -89, -59 }, { 13, 7 }, "ZL" }, { HidNpadButton_L, { -59, -59 }, { 13, 7 }, "L" },
    { HidNpadButton_R, { 59, -59 }, { 13, 7 }, "R" }, { HidNpadButton_ZR, { 89, -59 }, { 13, 7 }, "ZR" },
    { HidNpadButton_Minus, { -24, -34 }, { 7, 7 }, "-" }, { HidNpadButton_Plus, { 24, -34 }, { 7, 7 }, "+" },
    { HidNpadButton_X, { 74, -34 }, { 11, 11 }, "X" }, { HidNpadButton_Y, { 54, -14 }, { 11, 11 }, "Y" },
    { HidNpadButton_A, { 94, -14 }, { 11, 11 }, "A" }, { HidNpadButton_B, { 74, 6 }, { 11, 11 }, "B" },
};
static constexpr ImVec2 DPad = { -38, 24 };
static constexpr struct { u64 Button; ImVec2 Pos; } Arms[] =
{
    { HidNpadButton_Up, { 0, -12 } }, { HidNpadButton_Left, { -12, 0 } }, { HidNpadButton_Right, { 12, 0 } }, { HidNpadButton_Down, { 0, 12 } },
};
static constexpr struct { u64 Button; ImVec2 Pos; } Sticks[] = { { HidNpadButton_StickL, { -74, -14 } }, { HidNpadButton_StickR, { 38, 24 } } };

static PadState g_Pad;
static bool     g_CanSave; // or it would replace a file that couldn't be read
static bool     g_HasSaveFailed;

// not in main, the console can still be starting
static void LoadSettings()
{
    static bool was_loaded;
    if (was_loaded)
        return;
    was_loaded = true;
    char text[64];
    int is_shown;
    g_CanSave = Overlay_LoadSettings(text, sizeof(text));
    if (g_CanSave && sscanf(text, "shown = %d", &is_shown) == 1)
        Overlay_SetHudShown(is_shown != 0);
}

static bool Start()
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
    for (int i = Last - 1; i > 0; i -= 3)
        list->PathBezierCubicCurveTo(left(i), left(i - 1), left(i - 2), Segments);
    list->PathFillConcave(BodyColor);
}

static void DrawButton(ImDrawList* list, ImVec2 center, ImVec2 half_size, const char* name, bool is_down)
{
    const float radius = half_size.y, side = half_size.x - radius, quarter = M_PI / 2;
    list->PathArcTo(center - ImVec2(side, 0), radius, quarter, quarter * 3, Segments);
    list->PathArcTo(center + ImVec2(side, 0), radius, -quarter, quarter, Segments);
    list->PathFillConvex(is_down ? DownColor : UpColor);

    // centers the letter and not its line, on a pixel of the screen. rounded up, because its top pixels are often faint
    ImGui::PushFont(nullptr, radius * 1.6f);
    const float scale = ImGui::GetIO().DisplayFramebufferScale.y;
    const float width = ImGui::CalcTextSize(name).x; // first, because a letter that is new to the font moves the others in memory
    const ImFontGlyph* glyph = ImGui::GetFontBaked()->FindGlyph(name[0]);
    const ImVec2 pos = center - ImVec2(width, glyph->Y0 + glyph->Y1) / 2;
    list->PushDrawFlag(ImDrawFlags_TextNoPixelSnap, true);
    list->AddText(ImVec2(std::round(pos.x * scale), std::floor(pos.y * scale)) / scale, is_down ? BodyColor : NameColor, name);
    list->PopDrawFlag();
    ImGui::PopFont();
}

static void DrawController()
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 middle = ImGui::GetCursorScreenPos() + ImVec2(130, 78);
    const u64 buttons = padGetButtons(&g_Pad);

    DrawBody(list, middle);
    for (const auto& button : Buttons)
        DrawButton(list, middle + button.Pos, button.HalfSize, button.Name, buttons & button.Button);

    const auto draw_box = [&](ImVec2 center, ImVec2 half_size, ImU32 color) { list->AddRectFilled(center - half_size, center + half_size, color, 2); };
    draw_box(middle + DPad, ImVec2(6, 18), UpColor);
    draw_box(middle + DPad, ImVec2(18, 6), UpColor);
    for (const auto& arm : Arms)
        if (buttons & arm.Button)
            draw_box(middle + DPad + arm.Pos, ImVec2(6, 6), DownColor);

    for (int i = 0; i < 2; i++)
    {
        const HidAnalogStickState pos = padGetStickPos(&g_Pad, i);
        const ImVec2 center = middle + Sticks[i].Pos;
        list->AddCircleFilled(center, 22, WellColor, Segments * 2);
        list->AddCircleFilled(center + ImVec2(pos.x, -pos.y) * (8.0f / JOYSTICK_MAX), 14.5f, buttons & Sticks[i].Button ? DownColor : UpColor,
                              Segments * 2);
    }
    ImGui::Dummy(ImVec2(260, 186));
}

static void DrawHud()
{
    LoadSettings();
    if (!Overlay_IsHudShown() || !Start())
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
    LoadSettings();
    Theme::BeginWindow("Controller Display");
    static constexpr float width = 440; // the path of the log fits into one line
    bool is_shown = Overlay_IsHudShown();
    if (Theme::Settings(width).Switch("Show the controller", &is_shown))
    {
        Overlay_SetHudShown(is_shown);
        g_HasSaveFailed = g_CanSave && !Overlay_SaveSettings(is_shown ? "shown = 1\n" : "shown = 0\n");
    }
    if (!g_CanSave || g_HasSaveFailed)
    {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
        Theme::TextColored(Theme::ErrorColor, "Can't save that, see /logs/nx2-imgui-controller-display.log");
        ImGui::PopTextWrapPos();
    }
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
    return Overlay_Run(info);
}
