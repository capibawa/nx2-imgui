#define IMGUI_DEFINE_MATH_OPERATORS
#include "ui.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "mouse_control.h"
#include "nx2-imgui/theme/buttons.h"
#include "raster.h"
#include <algorithm>
#include <stdlib.h>
#include <utility>

#if IMGUI_VERSION_NUM < 19310
#error "dear imgui 1.93.1 or later is required"
#endif
#ifndef IMGUI_USER_CONFIG
#error "compile everything, imgui's files too, with -DIMGUI_USER_CONFIG='\"nx2-imgui/imgui_config.h\"', or with nx2-imgui/mod_config.h in a mod"
#endif

static constexpr float StickDeadZone = 0.25f;
static constexpr int   MaxOldSizes = 4;
static constexpr float WheelSpeed = 20; // as fast as imgui scrolls with a stick

static u64     g_LastTick;
static bool    g_WasTouching, g_WasPointing, g_WasPressed;
static int     g_PressedPopups; // how many were open when a finger or the mouse was pressed
static float   g_Wheel;         // that imgui didn't get yet
static bool    g_WasScrolled;
static int     g_LostFocus; // for how many pictures what had the focus is gone
static u64     g_Ignored;   // buttons that only brought the highlight back, until they are released
static u64     g_Direction; // of the left stick
static ImGuiID g_MovedFrom; // what had the highlight before it moved into view
static bool    g_WasFull;   // the font texture, although all letters were dropped before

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
    io.MouseDragThreshold = 10; // a finger often slips a bit in a tap. imgui's 6 are less than a millimeter in handheld mode
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad | ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
    io.BackendPlatformName = io.BackendRendererName = "nx2-imgui-overlay";
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
    io.Fonts->TexMaxWidth = io.Fonts->TexMaxHeight = RasterMaxTextureSize;
    ImFontConfig font;
    font.SizePixels = 20.0f;
    font.PixelSnapH = true; // or the same letter looks different each time
    io.Fonts->AddFontDefaultVector(&font);
    ImGuiStyle& style = ImGui::GetStyle();
    style.TouchExtraPadding = ImVec2(4, 4);
    // text is quicker to blend on top of solid colors
    style.Colors[ImGuiCol_WindowBg].w = 1.0f;
    style.Colors[ImGuiCol_PopupBg].w = 1.0f;
    // the keyboard has its own cursor, and doesn't replace what is selected in the field
    style.Colors[ImGuiCol_InputTextCursor].w = style.Colors[ImGuiCol_TextSelectedBg].w = 0.0f;
    Ui_Reopen();
}

// the system's letters are larger than imgui's and a bit higher, so that a small ś looks like a capital one
static void AddSystemLetters(void* data, int size, ImFontConfig config)
{
    static constexpr ImWchar symbols[] = { 0x2000, 0xFFFF, 0 }, wrong[] = { u'Ó', u'Ó', 0 };
    const ImVector<ImFontConfig*>& sources = ImGui::GetIO().Fonts->Fonts[0]->Sources;
    config.GlyphExcludeRanges = symbols;
    config.ExtraSizeScale = 0.8f;
    config.GlyphOffset = sources[0]->GlyphOffset;
    ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data, size, sources[0]->SizePixels, &config);
    // imgui's doesn't have the accent
    sources[0]->GlyphExcludeRanges = (ImWchar*)ImMemdup(wrong, sizeof(wrong));
}

void Ui_AddSystemFont(SystemFont type, void* data, int size)
{
    ImFontConfig config;
    config.DstFont = ImGui::GetIO().Fonts->Fonts[0];
    config.MergeMode = config.PixelSnapH = true;
    config.FontDataOwnedByAtlas = false;
    if (type == SystemFont_Standard)
        AddSystemLetters(data, size, config);
    ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data, size, 0.0f, &config);
}

// how far a stick is tilted in one direction, from 0 at the end of its dead zone to 1
static float GetTilt(int value) { return ImSaturate(((float)value / JOYSTICK_MAX - StickDeadZone) / (1.0f - StickDeadZone)); }

static void AddStick(HidAnalogStickState stick, ImGuiKey left, ImGuiKey right, ImGuiKey up, ImGuiKey down)
{
    const auto add = [](ImGuiKey key, float tilt) { ImGui::GetIO().AddKeyAnalogEvent(key, tilt > 0.0f, tilt); };
    add(left, GetTilt(-stick.x));
    add(right, GetTilt(stick.x));
    add(up, GetTilt(stick.y));
    add(down, GetTilt(-stick.y));
}

u64 Ui_GetDirection(HidAnalogStickState stick, u64 last)
{
    static constexpr int min = JOYSTICK_MAX / 2, min_held = JOYSTICK_MAX * 2 / 5;
    const bool is_x = last & (HidNpadButton_Left | HidNpadButton_Right);
    const int held = last == 0 ? 0 : (is_x ? stick.x : stick.y) * (last & (HidNpadButton_Right | HidNpadButton_Up) ? 1 : -1);
    if (held > min_held && abs(is_x ? stick.y : stick.x) < held * 5 / 4)
        return last;
    if (abs(stick.x) > abs(stick.y))
        return stick.x > min ? HidNpadButton_Right : stick.x < -min ? HidNpadButton_Left : 0;
    return stick.y > min ? HidNpadButton_Up : stick.y < -min ? HidNpadButton_Down : 0;
}

// to an item that is in view, or none if the one with the focus is. at least half of it
static ImGuiDir GetShownDirection()
{
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiWindow* window = g.NavWindow;
    // a title bar or menu bar doesn't scroll
    if (window == nullptr || g.NavId == 0 || g.NavLayer != ImGuiNavLayer_Main)
        return ImGuiDir_None;
    const ImRect item = ImGui::WindowRectRelToAbs(g.NavWindow, window->NavRectRel[g.NavLayer]);
    // the windows around a list can hide it too
    for (;; window = window->ParentWindow)
    {
        // half of a taller one may never be in view
        const bool is_taller = item.GetHeight() > window->InnerRect.GetHeight();
        const float y = is_taller ? ImClamp(window->InnerRect.GetCenter().y, item.Min.y, item.Max.y) : item.GetCenter().y;
        // if it can't be scrolled there, the item is only gone for a moment and the window got smaller
        if (y < window->InnerRect.Min.y && window->Scroll.y > 0)
            return ImGuiDir_Down;
        if (y > window->InnerRect.Max.y && window->Scroll.y < window->ScrollMax.y)
            return ImGuiDir_Up;
        if ((window->Flags & ImGuiWindowFlags_ChildWindow) == 0)
            break;
    }
    // a finger can press parts of a row that have no highlight. its buttons are at the right
    return g.NavIdItemFlags & ImGuiItemFlags_NoNav ? ImGuiDir_Right : ImGuiDir_None;
}

static void MoveFocusIntoView()
{
    ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiDir dir = GetShownDirection();
    if (dir == ImGuiDir_None || g.NavMoveSubmitted || g.NavMoveForwardToNextFrame)
        return;
    g.NavInputSource = ImGuiInputSource_Gamepad; // or it starts at the old item, out of view
    g_MovedFrom = g.NavId;
    // or it cuts off a row at the edge of a list, and its buttons are no longer next to it
    const ImGuiNavMoveFlags keep_height = dir == ImGuiDir_Right ? ImGuiNavMoveFlags_LoopY : ImGuiNavMoveFlags_None;
    ImGui::NavMoveRequestForward(dir, dir, ImGuiNavMoveFlags_AlsoScoreVisibleSet | keep_height, ImGuiScrollFlags_None);
}

// call it after ImGui::NewFrame(). at the end of a list, the right stick goes on with the window around it, like a finger.
// tilt is negative for down
static void ScrollAround(float tilt)
{
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiWindow* window = g.NavWindow;
    // those that imgui doesn't scroll either
    if (window == nullptr || window->Flags & ImGuiWindowFlags_NoNavInputs || g.NavWindowingTarget != nullptr)
        return;
    const auto is_at_end = [&](const ImGuiWindow* window) { return tilt > 0 ? window->Scroll.y <= 0 : window->Scroll.y >= window->ScrollMax.y; };
    while (window->Flags & ImGuiWindowFlags_ChildWindow && is_at_end(window))
    {
        // or imgui scrolls it past its end once it's out of view
        ImGui::SetScrollY(window, tilt > 0 ? 0 : window->ScrollMax.y);
        window = window->ParentWindow;
    }
    // as fast as imgui scrolls the list
    if (window != g.NavWindow && !is_at_end(window))
        ImGui::SetScrollY(window, ImTrunc(window->Scroll.y - IM_ROUND(window->FontRefSize * 100 * g.IO.DeltaTime) * tilt));
}

// call it before the next picture. between items that are far apart, imgui would scroll to the next one, or to the top
static void KeepScroll()
{
    ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiID from = std::exchange(g_MovedFrom, 0);
    const auto is_in_view = [](const ImGuiNavItemData& item)
    {
        if (item.ID == 0)
            return false;
        const float y = ImGui::WindowRectRelToAbs(item.Window, item.RectRel).GetCenter().y;
        return y >= item.Window->InnerRect.Min.y && y <= item.Window->InnerRect.Max.y;
    };
    if (from == 0 || !g.NavMoveSubmitted || is_in_view(g.NavMoveResultLocal) || is_in_view(g.NavMoveResultLocalVisible) || is_in_view(g.NavMoveResultOther))
        return;
    ImGui::NavMoveRequestCancel();
    if (g.NavId == 0)
        g.NavId = from;
}

static void ShowHighlight()
{
    ImGui::SetNavCursorVisible(true);
    // or it's only a frame until the d-pad is used, and what is in it doesn't get lighter
    ImGui::GetCurrentContext()->NavHighlightItemUnderNav = true;
}

// returns the buttons that imgui gets
static u64 UpdateFocus(const InputState& in, u64 buttons)
{
    static constexpr u64 moves = HidNpadButton_Left | HidNpadButton_Up | HidNpadButton_Right | HidNpadButton_Down;
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    // a window without a highlight can use them itself
    if (g.NavWindow != nullptr && g.NavWindow->Flags & ImGuiWindowFlags_NoNavInputs)
        return buttons;
    g_Ignored &= buttons;
    const u64 pressed = buttons & ~g_Ignored;
    const bool is_visible = g.NavCursorVisible;
    // a touch hides the highlight, and what has it can be out of view. then a button only shows it
    if (!in.Touching && ((!is_visible && pressed & moves) || (pressed & HidNpadButton_A && (!is_visible || GetShownDirection() != ImGuiDir_None))))
    {
        g_Ignored |= pressed & (moves | HidNpadButton_A);
        ShowHighlight();
        MoveFocusIntoView();
    }
    return buttons & ~g_Ignored;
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

// imgui doesn't try a letter again, and only drops sizes that aren't used anymore
static void DropLettersIfFull()
{
    g_WasFull = std::exchange(g_FontTextureFull, false);
    if (!g_WasFull)
        return;
    ImFontAtlas* fonts = ImGui::GetIO().Fonts;
    ImFontAtlasBuildDiscardBakes(fonts, 0);
    // or it does that while it draws, and a picture with two new textures is too large to send
    ImFontAtlasTextureRepack(fonts, fonts->TexData->Width, fonts->TexData->Height);
}

// each size with an icon or a korean character takes 400 KB, and imgui keeps old ones until the texture is full
static void DropOldSizes()
{
    ImFontAtlas* fonts = ImGui::GetIO().Fonts;
    if (fonts->Builder->BakedPool.Size - fonts->Builder->BakedDiscardedCount > MaxOldSizes)
        ImFontAtlasBuildDiscardBakes(fonts, 1);
}

// a finger or the mouse
static void SendPointer(const InputState& in, const MouseInput& mouse)
{
    ImGuiIO& io = ImGui::GetIO();
    // a slider that a controller changes keeps everything else from being touched, until a or b
    const bool is_pressed = in.Touching || mouse.Left;
    if (is_pressed && !g_WasPressed && ImGui::GetCurrentContext()->ActiveIdSource == ImGuiInputSource_Gamepad)
        ImGui::ClearActiveID();
    // a finger lets go where it was
    const bool is_pointing = in.Mouse != MouseSide_None && !in.Touching && !g_WasTouching;
    if (in.Touching || g_WasTouching)
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    else if (is_pointing || g_WasPointing)
        io.AddMouseSourceEvent(ImGuiMouseSource_Mouse);
    io.MouseDrawCursor = is_pointing;
    // as after a touch, or two items look chosen
    if (is_pointing && !g_WasPointing)
    {
        ImGui::SetNavCursorVisible(false);
        ImGui::GetCurrentContext()->NavHighlightItemUnderNav = false;
    }
    g_Wheel = is_pointing ? g_Wheel + mouse.Wheel * WheelSpeed * io.DeltaTime : 0;
    // imgui takes the wheel and a new position in separate pictures, so take turns or they queue up
    g_WasScrolled = g_Wheel != 0 && !g_WasScrolled && is_pressed == g_WasPressed;
    if (g_WasScrolled)
        io.AddMouseWheelEvent(0, std::exchange(g_Wheel, 0.0f));
    else if (is_pointing)
        io.AddMousePosEvent(in.MouseX, in.MouseY);
    else if (in.Touching)
        io.AddMousePosEvent(in.TouchX, in.TouchY);
    // before the button, or what it was on would count as clicked
    else if (g_WasPointing)
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, is_pressed);
    io.AddMouseButtonEvent(ImGuiMouseButton_Right, mouse.Right);
    if (g_WasTouching && !in.Touching)
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    g_WasTouching = in.Touching;
    g_WasPointing = is_pointing;
    g_WasPressed = is_pressed;
}

static void SendInput(const InputState& in, const MouseInput& mouse)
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
    g_Direction = Ui_GetDirection(in.StickL, g_Direction);
    const u64 buttons = UpdateFocus(in, in.Buttons | g_Direction);
    for (int bit = 0; bit < IM_COUNTOF(keys); bit++)
        io.AddKeyEvent(keys[bit], (buttons >> bit & 1) != 0);
    // imgui scrolls with the left one, and has no use for the right one
    AddStick(in.StickR, ImGuiKey_GamepadLStickLeft, ImGuiKey_GamepadLStickRight, ImGuiKey_GamepadLStickUp, ImGuiKey_GamepadLStickDown);
    SendPointer(in, mouse);
}

// a tap next to an open list only closes it. where the finger lets go, it would still highlight what is there for one picture
static void IgnoreClosingTap()
{
    ImGuiContext& g = *ImGui::GetCurrentContext();
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        g_PressedPopups = g.OpenPopupStack.Size;
    if (g.IO.MouseSource == ImGuiMouseSource_TouchScreen && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && g.OpenPopupStack.Size < g_PressedPopups)
        g.HoveredWindow = nullptr;
}

void Ui_NewFrame(InputState in, const OverlayStatus& status)
{
    const MouseInput mouse = Mouse_Take(in);
    // for sharp text
    const float scale = status.Height / 720.0f;
    ImGui::GetIO().DisplayFramebufferScale = ImVec2(scale, scale);
    Theme::SetLight(status.LightTheme);
    const u64 tick = armGetSystemTick();
    ImGui::GetIO().DeltaTime = ImMax(armTicksToNs(tick - g_LastTick) / 1e9f, 0.0001f);
    g_LastTick = tick;
    KeepScroll();
    SendInput(in, mouse);
    DropOldSizes();
    DropLettersIfFull();
    ImGui::NewFrame();
    IgnoreClosingTap();
    if (const float tilt = GetTilt(in.StickR.y) - GetTilt(-in.StickR.y); tilt != 0)
        ScrollAround(tilt);
    RestoreFocus();
}

// at 1080p a window can start half a pixel off. its title bar and the part below would then both only cover half of the
// pixels between them, and the game shows through. a list can also be scrolled by half a pixel, which would blur it
static void MoveToPixels(ImGuiWindow* window, ImVec2 scale)
{
    const auto get_move = [&](ImVec2 pos) { return ImFloor(pos * scale) / scale - pos; };
    const ImVec2 clip_move = get_move(window->RootWindow->Pos);
    const ImVec2 move = window->Flags & ImGuiWindowFlags_ChildWindow ? get_move(window->Pos - window->Scroll) : clip_move;
    if (move.x != 0 || move.y != 0)
        for (ImDrawVert& vtx : window->DrawList->VtxBuffer)
            vtx.pos += move;
    if (clip_move.x != 0 || clip_move.y != 0)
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

bool Ui_HasOldTexture()
{
    const ImVector<ImTextureData*>& textures = ImGui::GetIO().Fonts->TexList;
    return !g_WasFull && std::any_of(textures.begin(), textures.end(), [](const ImTextureData* tex) { return tex->WantDestroyNextFrame && tex->Status != ImTextureStatus_OK; });
}

bool Ui_HasMissingLetters() { return g_FontTextureFull && !g_WasFull; }

static bool HasLostFocus()
{
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiWindow* window = g.NavWindow;
    if (window == nullptr || !window->Active || window->SkipItems)
        return false;
    // a menu can leave out what is out of view, so it isn't gone. the d-pad and a go on from what is in view
    if (g.NavId != 0 && !g.NavIdIsAlive && (GetShownDirection() == ImGuiDir_Up || GetShownDirection() == ImGuiDir_Down))
        return false;
    // there can be only text in it, and in the window around it
    if (g.NavId == 0 && (window->RootWindowForNav->DC.NavLayersActiveMaskNext & (1 << g.NavLayer)) == 0)
        return false;
    // the parts of a list that it's dragged by can't have the focus, but a controller goes on from there if they aren't gone too
    const bool is_part = g.NavId != 0 && g.NavIdItemFlags & ImGuiItemFlags_NoNav && window->NavRectRel[g.NavLayer].Min.y < window->ContentSize.y;
    return !g.NavIdIsAlive && !is_part && g.NavInitResult.ID == 0 && !g.NavMoveSubmitted;
}

void Ui_Render()
{
    static bool was_logged;
    if (g_FontTextureFull && !was_logged)
        Overlay_Log("letters are missing, they don't all fit into the font texture");
    was_logged |= g_FontTextureFull;
    g_LostFocus = HasLostFocus() ? g_LostFocus + 1 : 0;
    ImGui::Render();
    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
        if (window->Active)
            MoveToPixels(window, ImGui::GetIO().DisplayFramebufferScale);
}

void Ui_Reopen()
{
    Keyboard_Close();
    ImGuiIO& io = ImGui::GetIO();
    io.ClearEventsQueue();
    io.ClearInputKeys();
    io.ClearInputMouse();
    g_WasTouching = g_WasPointing = g_WasPressed = g_WasScrolled = false;
    g_Wheel = 0;
    g_Ignored = g_Direction = 0;
    g_LastTick = armGetSystemTick();
    // or a single press confirms what was asked before the menu closed
    Theme::Detail::g_Question = {};
    // or what a finger was on when the menu closed hides the highlight again
    ImGui::ClearActiveID();
    // or a does nothing before the d-pad was used
    ShowHighlight();
    // or the highlight disappears when the right stick is used first
    ImGui::GetCurrentContext()->NavInputSource = ImGuiInputSource_Gamepad;
}
