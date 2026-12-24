#define IMGUI_DEFINE_MATH_OPERATORS
#include "ui.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "picture.h"
#include <algorithm>

#if IMGUI_VERSION_NUM < 19310
#error "dear imgui 1.93.1 or later is required"
#endif

static constexpr float StickDeadZone = 0.25f;

static u64  g_LastTick;
static bool g_WasTouching;
static int  g_LostFocus; // for how many pictures what had the focus is gone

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
    io.ConfigNavEscapeClearFocusItem = false; // or b leaves a controller without a focus
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad | ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
    io.BackendPlatformName = io.BackendRendererName = "nx2-imgui-overlay";
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
    io.Fonts->TexMaxWidth = io.Fonts->TexMaxHeight = PictureMaxTextureSize;
    ImFontConfig font;
    font.SizePixels = 20.0f;
    font.PixelSnapH = true; // or the same letter looks different each time
    io.Fonts->AddFontDefaultVector(&font);
    ImGuiStyle& style = ImGui::GetStyle();
    style.TouchExtraPadding = ImVec2(4, 4);
    // text is quicker to blend on top of solid colors
    style.Colors[ImGuiCol_WindowBg].w = 1.0f;
    style.Colors[ImGuiCol_PopupBg].w = 1.0f;
    Ui_Reopen();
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

// call it after ImGui::NewFrame(). a controller would do nothing without a focus
static void RestoreFocus()
{
    ImGuiWindow* window = ImGui::GetCurrentContext()->NavWindow;
    // after a tap next to the windows
    if (window == nullptr)
        ImGui::FocusTopMostWindowUnderOne(nullptr, nullptr, nullptr, ImGuiFocusRequestFlags_RestoreFocusedChild);
    // not after one, that also happens when a popup closes
    else if (g_LostFocus >= 2)
    {
        // a finger may be scrolling it
        if (ImGui::GetCurrentContext()->NavCursorVisible)
            ImGui::SetScrollY(window, 0);
        ImGui::NavInitWindow(window, true);
    }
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
    // for sharp text
    const float scale = status.Height / 720.0f;
    ImGui::GetIO().DisplayFramebufferScale = ImVec2(scale, scale);
    const u64 tick = armGetSystemTick();
    ImGui::GetIO().DeltaTime = ImMax(armTicksToNs(tick - g_LastTick) / 1e9f, 0.0001f);
    g_LastTick = tick;
    SendInput(in);
    ImGui::NewFrame();
    RestoreFocus();
}

// at 1080p a window can start half a pixel off. its title bar and the part below would then both only cover half of the
// pixels between them, and the game shows through. a list can also be scrolled by half a pixel, which would blur it
static void MoveToPixels(ImGuiWindow* window, ImVec2 scale)
{
    const auto get_move = [&](ImVec2 pos) { return ImFloor(pos * scale) / scale - pos; };
    const ImVec2 clip_move = get_move(window->RootWindow->Pos);
    const ImVec2 move = window->Flags & ImGuiWindowFlags_ChildWindow ? get_move(window->Pos - window->Scroll) : clip_move;
    for (ImDrawVert& vtx : window->DrawList->VtxBuffer)
        vtx.pos += move;
    for (ImDrawCmd& cmd : window->DrawList->CmdBuffer)
        cmd.ClipRect += ImVec4(clip_move.x, clip_move.y, clip_move.x, clip_move.y);
}

// a window gets the size of what was in it in the last picture
static bool HasOldSize(const ImGuiWindow* window)
{
    if (!window->Active || window->SkipItems || !(window->Flags & ImGuiWindowFlags_AlwaysAutoResize) || window->Flags & ImGuiWindowFlags_ChildWindow)
        return false;
    const ImVec2 size = ImMax(window->DC.CursorMaxPos, window->DC.IdealMaxPos) - window->DC.CursorStartPos, fixed = window->ContentSizeExplicit;
    return (fixed.x == 0 && ImTrunc(size.x) != window->ContentSizeIdeal.x) || (fixed.y == 0 && ImTrunc(size.y) != window->ContentSizeIdeal.y);
}

bool Ui_HasOldSizes()
{
    const ImVector<ImGuiWindow*>& windows = ImGui::GetCurrentContext()->Windows;
    return std::any_of(windows.begin(), windows.end(), HasOldSize);
}

static bool HasLostFocus()
{
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiWindow* window = g.NavWindow;
    if (window == nullptr || !window->Active || window->SkipItems)
        return false;
    // there can be only text in it
    if (g.NavId == 0 && (window->DC.NavLayersActiveMaskNext & (1 << g.NavLayer)) == 0)
        return false;
    // the parts of a list that it's dragged by can't have the focus, but a controller goes on from there
    const bool is_there = g.NavIdIsAlive || (g.NavIdItemFlags & ImGuiItemFlags_NoNav) != 0;
    return !is_there && g.NavInitResult.ID == 0 && !g.NavMoveSubmitted;
}

void Ui_Render()
{
    g_LostFocus = HasLostFocus() ? g_LostFocus + 1 : 0;
    ImGui::Render();
    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
        if (window->Active)
            MoveToPixels(window, ImGui::GetIO().DisplayFramebufferScale);
}

void Ui_Reopen()
{
    ImGuiIO& io = ImGui::GetIO();
    io.ClearEventsQueue();
    io.ClearInputKeys();
    io.ClearInputMouse();
    g_WasTouching = false;
    g_LastTick = armGetSystemTick();
    // or a does nothing before the d-pad was used
    ImGui::SetNavCursorVisible(true);
}
