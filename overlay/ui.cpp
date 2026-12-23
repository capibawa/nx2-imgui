#include "ui.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "picture.h"

#if IMGUI_VERSION_NUM < 19310
#error "dear imgui 1.93.1 or later is required"
#endif

static constexpr float StickDeadZone = 0.25f;

static u64  g_LastTick;
static bool g_WasTouching;

void Ui_Init()
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(1280, 720);
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    io.ConfigNavSwapGamepadButtons = true;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad | ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
    io.BackendPlatformName = io.BackendRendererName = "nx2-imgui-overlay";
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
    io.Fonts->TexMaxWidth = io.Fonts->TexMaxHeight = PictureMaxTextureSize;
    ImFontConfig font;
    font.SizePixels = 20.0f;
    io.Fonts->AddFontDefaultVector(&font);
    ImGuiStyle& style = ImGui::GetStyle();
    style.TouchExtraPadding = ImVec2(4, 4);
    // text is quicker to blend on top of solid colors
    style.Colors[ImGuiCol_WindowBg].w = 1.0f;
    style.Colors[ImGuiCol_PopupBg].w = 1.0f;
    g_LastTick = armGetSystemTick();
    g_WasTouching = false;
}

static void AddStick(HidAnalogStickState stick, ImGuiKey left, ImGuiKey right, ImGuiKey up, ImGuiKey down)
{
    const auto add = [](ImGuiKey key, float v)
    {
        v = ImSaturate((v / JOYSTICK_MAX - StickDeadZone) / (1.0f - StickDeadZone));
        ImGui::GetIO().AddKeyAnalogEvent(key, v > 0.0f, v);
    };
    add(left, -(float)stick.x);
    add(right, (float)stick.x);
    add(up, (float)stick.y);
    add(down, -(float)stick.y);
}

static void SendInput(const InputState& in)
{
    ImGuiIO& io = ImGui::GetIO();
    // in HidNpadButton bit order. imgui names face buttons by position
    static constexpr ImGuiKey keys[] =
    {
        ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceUp, ImGuiKey_GamepadFaceLeft,
        ImGuiKey_GamepadL3, ImGuiKey_GamepadR3, ImGuiKey_GamepadL1, ImGuiKey_GamepadR1, ImGuiKey_GamepadL2, ImGuiKey_GamepadR2,
        ImGuiKey_GamepadStart, ImGuiKey_GamepadBack,
        ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadDpadDown,
    };
    static_assert(HidNpadButton_A == 1 && HidNpadButton_Down == 1 << (IM_COUNTOF(keys) - 1));
    for (int bit = 0; bit < IM_COUNTOF(keys); bit++)
        io.AddKeyEvent(keys[bit], (in.Buttons >> bit & 1) != 0);
    AddStick(in.StickL, ImGuiKey_GamepadLStickLeft, ImGuiKey_GamepadLStickRight, ImGuiKey_GamepadLStickUp, ImGuiKey_GamepadLStickDown);
    AddStick(in.StickR, ImGuiKey_GamepadRStickLeft, ImGuiKey_GamepadRStickRight, ImGuiKey_GamepadRStickUp, ImGuiKey_GamepadRStickDown);

    if (in.Touching || g_WasTouching)
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    if (in.Touching)
        io.AddMousePosEvent(in.TouchX, in.TouchY);
    io.AddMouseButtonEvent(0, in.Touching);
    if (g_WasTouching && !in.Touching)
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    g_WasTouching = in.Touching;
}

void Ui_NewFrame(const InputState& in, const OverlayStatus& status)
{
    // for sharp text. handheld is turned, its width goes down the screen
    const float scale = (status.Handheld ? status.Width : status.Height) / 720.0f;
    ImGui::GetIO().DisplayFramebufferScale = ImVec2(scale, scale);
    const u64 tick = armGetSystemTick();
    ImGui::GetIO().DeltaTime = ImMax(armTicksToNs(tick - g_LastTick) / 1e9f, 0.0001f);
    g_LastTick = tick;
    SendInput(in);
    ImGui::NewFrame();
}

void Ui_Reopen()
{
    ImGuiIO& io = ImGui::GetIO();
    io.ClearEventsQueue();
    io.ClearInputKeys();
    io.ClearInputMouse();
    g_WasTouching = false;
    g_LastTick = armGetSystemTick();
}
