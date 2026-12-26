// shares the controller, the touch screen and the mouse between the app and imgui

#include "../common/app.h"
#include "nx2-imgui/theme.h"
#include <math.h>

static constexpr float StickDeadZone = 0.15f, Speed = 600, Radius = 30;

// each way to hold the controllers has a sensor of its own, and a pair of joy-cons has two
struct Motion
{
    enum { Handheld, Pro, PairLeft, PairRight, Left, Right, COUNT };
    HidSixAxisSensorHandle Handles[COUNT];

    void Create()
    {
        App::Check(hidGetSixAxisSensorHandles(&Handles[Handheld], 1, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld));
        App::Check(hidGetSixAxisSensorHandles(&Handles[Pro], 1, HidNpadIdType_No1, HidNpadStyleTag_NpadFullKey));
        App::Check(hidGetSixAxisSensorHandles(&Handles[PairLeft], 2, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyDual));
        App::Check(hidGetSixAxisSensorHandles(&Handles[Left], 1, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyLeft));
        App::Check(hidGetSixAxisSensorHandles(&Handles[Right], 1, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyRight));
        for (const HidSixAxisSensorHandle handle : Handles)
            App::Check(hidStartSixAxisSensor(handle));
    }

    void Destroy()
    {
        for (const HidSixAxisSensorHandle handle : Handles)
            hidStopSixAxisSensor(handle);
    }

    HidSixAxisSensorState Read(const PadState& pad) const
    {
        const u32 style = padGetStyleSet(&pad);
        const bool has_right = padGetAttributes(&pad) & HidNpadAttribute_IsRightConnected;
        const int index = style & HidNpadStyleTag_NpadHandheld ? Handheld
            : style & HidNpadStyleTag_NpadFullKey ? Pro
            : style & HidNpadStyleTag_NpadJoyLeft ? Left
            : style & HidNpadStyleTag_NpadJoyRight ? Right
            : has_right ? PairRight : PairLeft;
        HidSixAxisSensorState state = {};
        hidGetSixAxisSensorStates(Handles[index], &state, 1);
        return state;
    }
};

static ImVec2 ReadStick(const PadState& pad, int index)
{
    const HidAnalogStickState stick = padGetStickPos(&pad, index);
    return ImVec2((float)stick.x / JOYSTICK_MAX, (float)stick.y / JOYSTICK_MAX);
}

// the icon of a button, and what the button does
static void DrawButtonHint(ImWchar icon, const char* text)
{
    const float size = ImGui::GetFontSize();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    DrawButtonIcon(ImGui::GetWindowDrawList(), ImVec2(pos.x + size / 2, pos.y + size / 2 + 2), icon, DimColor); // letters are a bit below the middle
    ImGui::Dummy(ImVec2(size, size));
    ImGui::SameLine(0, 6);
    ImGui::TextDisabled("%s", text);
}

static void DrawValues(const App& app, const HidSixAxisSensorState& motion, bool* is_imguis)
{
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(40, 40), ImGuiCond_Once);
    BeginWindow("Input");
    ThemeCheckbox("ImGui uses the controller", is_imguis);
    DrawButtonHint(0xE0F0, "Switch");
    ImGui::SameLine(0, 2 * Gap);
    DrawButtonHint(0xE0EF, "Close");
    Separator();
    for (const int i : { 0, 1 })
    {
        const ImVec2 stick = ReadStick(app.Pad, i);
        ImGui::Text("%-12s %5.2f %5.2f", i == 0 ? "Left stick" : "Right stick", stick.x, stick.y);
    }
    ImGui::Text("Buttons       %08lx", padGetButtons(&app.Pad));
    ImGui::Text("Motion       %5.2f %5.2f %5.2f", motion.angle.x, motion.angle.y, motion.angle.z);
    if (ImGui::IsMousePosValid())
        ImGui::Text("%-12s %5.0f %5.0f%s", io.MouseSource == ImGuiMouseSource_TouchScreen ? "Touch" : "Mouse", io.MousePos.x, io.MousePos.y,
                    io.WantCaptureMouse ? ", for ImGui" : "");
    else
        ImGui::Text("No touch or mouse");
    ImGui::End();
}

int main(int, char**)
{
    App app;
    app.Create();
    Motion motion;
    motion.Create();

    ImGuiIO& io = ImGui::GetIO();
    bool is_imguis = true;
    ImVec2 ball(900, 360);
    while (app.BeginFrame())
    {
        // the controller is for one of them at a time
        if (padGetButtonsDown(&app.Pad) & HidNpadButton_Minus)
            is_imguis = !is_imguis;
        const ImVec2 stick = ReadStick(app.Pad, 0);
        if (!is_imguis && hypotf(stick.x, stick.y) > StickDeadZone)
        {
            ball.x += stick.x * Speed * io.DeltaTime;
            ball.y -= stick.y * Speed * io.DeltaTime;
        }
        // imgui only wants touches and clicks on its windows
        if (!io.WantCaptureMouse && ImGui::IsMouseDown(ImGuiMouseButton_Left))
            ball = io.MousePos;
        ball.x = std::clamp(ball.x, Radius, io.DisplaySize.x - Radius);
        ball.y = std::clamp(ball.y, Radius, io.DisplaySize.y - Radius);

        // the line turns with the controller
        const HidSixAxisSensorState state = motion.Read(app.Pad);
        const float angle = state.angle.z * 2 * (float)M_PI;
        ImDrawList* list = ImGui::GetBackgroundDrawList();
        list->AddCircleFilled(ball, Radius, IM_COL32(55, 120, 205, 255));
        list->AddLine(ball, ImVec2(ball.x + cosf(angle) * Radius, ball.y - sinf(angle) * Radius), IM_COL32_WHITE, 4);

        PushTheme();
        DrawValues(app, state, &is_imguis);
        PopTheme();
        if (is_imguis)
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
        else
            io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
        app.EndFrame();
    }

    motion.Destroy();
    app.Destroy();
    return 0;
}
