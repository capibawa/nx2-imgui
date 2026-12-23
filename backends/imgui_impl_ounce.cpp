// dear imgui platform backend for libounce (switch 2)

#include "imgui.h"
#ifndef IMGUI_DISABLE
#include "imgui_impl_ounce.h"
#include "imgui_internal.h"
#include <float.h>
#include <string.h>

#if IMGUI_VERSION_NUM < 19310
#error "dear imgui 1.93.1 or later is required"
#endif

static constexpr float  LogicalHeight = 720.0f;
static constexpr s32    TouchWidth = 1280, TouchHeight = 720;
static constexpr s32    PointerWidth = 1920, PointerHeight = 1080;
static constexpr u64    PointerIdleNs = 2'000'000'000ULL;
static constexpr float  PointerWheelUnitsPerNotch = 120.0f; // found by testing
static constexpr float  StickDeadZone = 0.25f;
// in utf-16 units. the keyboard takes up to 500, but swkbdShow can write 1002
static constexpr int    KeyboardTextUnits = 500, KeyboardResultUnits = 1002;
static constexpr u32    KeyboardTextOffset = 0x14; // same as swkbdConfigSetInitialText
static constexpr Result KeyboardCanceled = MAKERESULT(Module_Libnx, LibnxError_LibAppletBadExit);

struct ImGui_ImplOunce_Data
{
    ImGui_ImplOunce_InitInfo    Info = {};
    u64                         LastTick = 0;
    bool                        TouchDown = false;
    PadPointer                  Pointer = {};
    PadPointerSide              PointingSide = PadPointerSide_None;
    u64                         PointerLastTick = 0;
    s32                         PointerWheel = 0;
    bool                        PointerScrolled = false;
    ImGuiID                     KeyboardField = 0;    // field the keyboard was last opened for
    bool                        PressIgnored = false; // press that closed the keyboard is still held
    bool                        SharedFonts = false;
};

static ImGui_ImplOunce_Data* GetBackendData()
{
    return ImGui::GetCurrentContext() ? (ImGui_ImplOunce_Data*)ImGui::GetIO().BackendPlatformUserData : nullptr;
}

static void UpdateDisplaySize(ImGui_ImplOunce_Data* bd)
{
    ImGuiIO& io = ImGui::GetIO();
    u32 width = 0, height = 0;
    if (R_FAILED(nwindowGetDimensions(bd->Info.Window, &width, &height)))
        width = height = 0;
    const float scale = height > 0 ? height / LogicalHeight : 1.0f;
    io.DisplaySize = ImVec2(width / scale, height / scale);
    io.DisplayFramebufferScale = ImVec2(scale, scale);
}

static void UpdateTouch(ImGui_ImplOunce_Data* bd, const HidTouchScreenState& state)
{
    ImGuiIO& io = ImGui::GetIO();
    if (state.count > 0 && !bd->PressIgnored)
    {
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        io.AddMousePosEvent(state.touches[0].x * io.DisplaySize.x / TouchWidth, state.touches[0].y * io.DisplaySize.y / TouchHeight);
        io.AddMouseButtonEvent(0, true);
        bd->TouchDown = true;
    }
    else if (bd->TouchDown)
    {
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        io.AddMouseButtonEvent(0, false);
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        bd->TouchDown = false;
    }
}

// joy-cons report mouse buttons even when held in the hand, so only movement turns the mouse on.
// touching, idling or using the other joy-con turns it off
static void UpdatePointer(ImGui_ImplOunce_Data* bd, bool touching)
{
    ImGuiIO& io = ImGui::GetIO();
    const u64 now = armGetSystemTick();
    PadPointer* pointer = &bd->Pointer;
    padPointerUpdate(pointer, bd->Info.Pad);

    const bool moved = pointer->active && (pointer->delta_x || pointer->delta_y);
    const bool was_pointing = bd->PointingSide != PadPointerSide_None;
    if (moved || pointer->wheel_delta_y != 0 || pointer->buttons_cur != 0)
        bd->PointerLastTick = now;
    if (touching || !pointer->active || armTicksToNs(now - bd->PointerLastTick) > PointerIdleNs)
        bd->PointingSide = PadPointerSide_None;
    else if (moved)
        bd->PointingSide = pointer->side;
    else if (pointer->side != bd->PointingSide)
        bd->PointingSide = PadPointerSide_None;

    const bool pointing = bd->PointingSide != PadPointerSide_None;
    const u32 buttons = bd->PressIgnored ? 0 : pointer->buttons_cur;
    io.MouseDrawCursor = pointing;
    if (pointing)
    {
        io.AddMouseSourceEvent(ImGuiMouseSource_Mouse);
        // imgui handles these in separate frames, so take turns or its event queue fills up
        bd->PointerWheel += pointer->wheel_delta_y;
        bd->PointerScrolled = was_pointing && bd->PointerWheel != 0 && !bd->PointerScrolled && pointer->buttons_cur == pointer->buttons_old;
        if (bd->PointerScrolled)
        {
            io.AddMouseWheelEvent(0.0f, bd->PointerWheel / PointerWheelUnitsPerNotch);
            bd->PointerWheel = 0;
        }
        else
            io.AddMousePosEvent(pointer->x * io.DisplaySize.x / PointerWidth, pointer->y * io.DisplaySize.y / PointerHeight);
        io.AddMouseButtonEvent(0, (buttons & HidMouseButton_Left) != 0);
        io.AddMouseButtonEvent(1, (buttons & HidMouseButton_Right) != 0);
        io.AddMouseButtonEvent(2, (buttons & HidMouseButton_Middle) != 0);
    }
    else if (was_pointing)
    {
        bd->PointerWheel = 0;
        for (int button = 0; button < 3; button++)
            io.AddMouseButtonEvent(button, false);
        if (!touching)
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
}

static void AddStick(HidAnalogStickState stick, ImGuiKey left, ImGuiKey right, ImGuiKey up, ImGuiKey down)
{
    ImGuiIO& io = ImGui::GetIO();
    const auto add = [&](ImGuiKey key, float v)
    {
        v = ImSaturate((v / JOYSTICK_MAX - StickDeadZone) / (1.0f - StickDeadZone));
        io.AddKeyAnalogEvent(key, v > 0.0f, v);
    };
    add(left, -(float)stick.x);
    add(right, (float)stick.x);
    add(up, (float)stick.y);
    add(down, -(float)stick.y);
}

static void UpdateGamepad(ImGui_ImplOunce_Data* bd)
{
    ImGuiIO& io = ImGui::GetIO();
    const PadState* pad = bd->Info.Pad;
    if (padIsConnected(pad))
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    else
        io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;

    u64 buttons = padGetButtons(pad);
    HidAnalogStickState stick_l = padGetStickPos(pad, 0), stick_r = padGetStickPos(pad, 1);
    // these are mouse input while pointing
    if (bd->PointingSide == PadPointerSide_Left)
    {
        buttons &= ~(u64)(HidNpadButton_L | HidNpadButton_ZL | HidNpadButton_StickL);
        stick_l = {};
    }
    if (bd->PointingSide == PadPointerSide_Right)
    {
        buttons &= ~(u64)(HidNpadButton_R | HidNpadButton_ZR | HidNpadButton_StickR);
        stick_r = {};
    }

    // in HidNpadButton bit order. imgui names face buttons by position
    static constexpr ImGuiKey keys[] =
    {
        ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceUp, ImGuiKey_GamepadFaceLeft,
        ImGuiKey_GamepadL3, ImGuiKey_GamepadR3, ImGuiKey_GamepadL1, ImGuiKey_GamepadR1, ImGuiKey_GamepadL2, ImGuiKey_GamepadR2,
        ImGuiKey_GamepadStart, ImGuiKey_GamepadBack,
        ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadDpadDown,
    };
    static_assert(HidNpadButton_A == 1 && HidNpadButton_Down == 1 << (IM_ARRAYSIZE(keys) - 1));
    for (int bit = 0; bit < IM_ARRAYSIZE(keys); bit++)
        io.AddKeyEvent(keys[bit], (buttons >> bit & 1) != 0);
    AddStick(stick_l, ImGuiKey_GamepadLStickLeft, ImGuiKey_GamepadLStickRight, ImGuiKey_GamepadLStickUp, ImGuiKey_GamepadLStickDown);
    AddStick(stick_r, ImGuiKey_GamepadRStickLeft, ImGuiKey_GamepadRStickRight, ImGuiKey_GamepadRStickUp, ImGuiKey_GamepadRStickDown);
}

static void AddKeyPress(ImGuiKey key)
{
    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(key, true);
    io.AddKeyEvent(key, false);
}

// the keyboard turns tabs into spaces, so swap them for an arrow. returns 0 if there are none
static u16 HideTabs(u16* text, ssize_t units)
{
    const auto contains = [=](u16 c) { for (ssize_t i = 0; i < units; i++) if (text[i] == c) return true; return false; };
    if (!contains('\t'))
        return 0;
    u16 mark = 0x2192; // or the next character that isn't in the text
    while (contains(mark))
        mark++;
    for (ssize_t i = 0; i < units; i++)
        if (text[i] == '\t')
            text[i] = mark;
    return mark;
}

static void RestoreTabs(char* text, u16 mark)
{
    char mark_utf8[5];
    const int mark_len = ImTextCharToUtf8(mark_utf8, mark);
    char* dst = text;
    for (const char* src = text; *src != 0;)
    {
        const bool is_mark = strncmp(src, mark_utf8, mark_len) == 0;
        *dst++ = is_mark ? '\t' : *src;
        src += is_mark ? mark_len : 1;
    }
    *dst = 0;
}

static void ReplaceText(ImGuiInputTextState* state, char* text)
{
    ImGuiIO& io = ImGui::GetIO();
    state->SelectAll();
    if (text[0] == 0)
        AddKeyPress(ImGuiKey_Delete);
    // InputText only takes tabs as key presses, and handles those before text. F24 pushes the tab to the next frame
    for (char* run = text; run != nullptr;)
    {
        char* tab = strchr(run, '\t');
        if (tab != nullptr)
            *tab = 0;
        io.AddInputCharactersUTF8(run);
        if (tab != nullptr && (state->Flags & ImGuiInputTextFlags_AllowTabInput))
        {
            AddKeyPress(ImGuiKey_F24);
            AddKeyPress(ImGuiKey_Tab);
        }
        else if (tab != nullptr)
            io.AddInputCharacter(' ');
        run = tab != nullptr ? tab + 1 : nullptr;
    }
}

static Result UpdateSoftwareKeyboard(ImGui_ImplOunce_Data* bd)
{
    ImGuiIO& io = ImGui::GetIO();
    if (!io.WantTextInput)
    {
        bd->KeyboardField = 0;
        return 0;
    }
    ImGuiInputTextState* state = ImGui::GetInputTextState(ImGui::GetActiveID());
    if (state == nullptr || state->ID == bd->KeyboardField || io.MouseDown[0])
        return 0;
    bd->KeyboardField = state->ID;

    // the keyboard would cut off longer text
    const ssize_t units = utf8_to_utf16(nullptr, (const uint8_t*)state->TextA.Data, 0);
    if (units < 0 || units > KeyboardTextUnits)
        return 0;

    SwkbdConfig config;
    Result rc = swkbdCreate(&config, 0);
    if (R_FAILED(rc))
        return rc;
    const bool multiline = (state->Flags & ImGuiInputTextFlags_Multiline) != 0;
    if (state->Flags & ImGuiInputTextFlags_Password)
        swkbdConfigMakePresetPassword(&config);
    else
    {
        swkbdConfigMakePresetDefault(&config);
        swkbdConfigSetReturnButtonFlag(&config, multiline);
    }
    // swkbdConfigSetInitialText stops at 249 units
    u16 tab_mark = 0;
    if (units > 0)
    {
        u16* initial = (u16*)&config.workbuf[KeyboardTextOffset];
        utf8_to_utf16(initial, (const uint8_t*)state->TextA.Data, units);
        tab_mark = HideTabs(initial, units);
        config.arg.arg.arg.initialStringOffset = KeyboardTextOffset;
        config.arg.arg.arg.initialStringSize = (u32)units;
    }
    const bool fixed_size = !(state->Flags & ImGuiInputTextFlags_CallbackResize);
    if (fixed_size && state->BufCapacity <= KeyboardTextUnits)
        swkbdConfigSetStringLenMax(&config, (u32)(state->BufCapacity - 1));
    // swkbdShow overflows smaller buffers
    ImVector<char> text;
    text.resize(KeyboardResultUnits * 3 + 1, 0);
    rc = swkbdShow(&config, text.Data, text.Size);
    swkbdClose(&config);

    // twice, so held buttons don't count as new presses
    padUpdate(bd->Info.Pad);
    padUpdate(bd->Info.Pad);
    bd->PressIgnored = true;

    if (R_FAILED(rc))
    {
        ImGui::ClearActiveID(); // escape would clear some fields
        return rc == KeyboardCanceled ? 0 : rc;
    }
    if (tab_mark != 0)
        RestoreTabs(text.Data, tab_mark);
    // InputText skips characters that don't fit but keeps adding shorter ones after them
    if (fixed_size && (int)strlen(text.Data) >= state->BufCapacity)
        text[(int)(ImTextFindPreviousUtf8Codepoint(text.Data, text.Data + state->BufCapacity) - text.Data)] = 0;
    if (strcmp(text.Data, state->TextA.Data) != 0)
        ReplaceText(state, text.Data);
    const bool ctrl_enter = multiline && !(state->Flags & ImGuiInputTextFlags_CtrlEnterForNewLine);
    io.AddKeyEvent(ImGuiMod_Ctrl, ctrl_enter);
    AddKeyPress(ImGuiKey_Enter);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    return 0;
}

Result ImGui_ImplOunce_Init(const ImGui_ImplOunce_InitInfo* info)
{
    ImGuiIO& io = ImGui::GetIO();
    IMGUI_CHECKVERSION();
    IM_ASSERT(io.BackendPlatformUserData == nullptr && "Already initialized a platform backend!");
    IM_ASSERT(info->Pad != nullptr);

    Result rc = hidSetTouchScreenOutputRanges(TouchWidth, TouchHeight);
    if (R_FAILED(rc))
        return rc;
    hidInitializeTouchScreen();

    PadPointer pointer = {};
    if (info->EnableJoyConMouse)
    {
        rc = padPointerInitialize(&pointer, PointerWidth, PointerHeight);
        if (R_FAILED(rc))
            return rc;
        // zl/zr: left, l/r: right, stick: middle
        const HidNmouseButtonConfigJoyLeftJcms left = { { 2, 1, 0, 0, 0, 0, 3, 0 } };
        const HidNmouseButtonConfigJoyRightJcms right = { { 2, 1, 0, 0, 0, 0, 3, 0 } };
        rc = hidSetNmouseButtonConfigJoyLeftJcms(&left);
        if (R_SUCCEEDED(rc))
            rc = hidSetNmouseButtonConfigJoyRightJcms(&right);
        if (R_FAILED(rc))
        {
            padPointerExit(&pointer);
            return rc;
        }
    }

    ImGui_ImplOunce_Data* bd = IM_NEW(ImGui_ImplOunce_Data)();
    bd->Info = *info;
    if (bd->Info.Window == nullptr)
        bd->Info.Window = nwindowGetDefault();
    bd->Pointer = pointer;
    bd->LastTick = armGetSystemTick();

    io.BackendPlatformUserData = bd;
    io.BackendPlatformName = "imgui_impl_ounce";
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_IsTouchScreen;
    io.ConfigNavSwapGamepadButtons = true;
    return 0;
}

void ImGui_ImplOunce_Shutdown()
{
    ImGui_ImplOunce_Data* bd = GetBackendData();
    IM_ASSERT(bd != nullptr && "No platform backend to shutdown, or already shutdown?");
    ImGuiIO& io = ImGui::GetIO();
    if (bd->Info.EnableJoyConMouse)
        padPointerExit(&bd->Pointer);
    if (bd->SharedFonts)
        plExit();
    io.BackendPlatformName = nullptr;
    io.BackendPlatformUserData = nullptr;
    io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
    ImGui::GetPlatformIO().ClearPlatformHandlers();
    IM_DELETE(bd);
}

Result ImGui_ImplOunce_NewFrame()
{
    ImGui_ImplOunce_Data* bd = GetBackendData();
    IM_ASSERT(bd != nullptr && "Context or backend not initialized! Did you call ImGui_ImplOunce_Init()?");
    ImGuiIO& io = ImGui::GetIO();

    Result rc = 0;
    if (bd->Info.EnableSoftwareKeyboard)
    {
        const u64 before = armGetSystemTick();
        rc = UpdateSoftwareKeyboard(bd);
        bd->LastTick += armGetSystemTick() - before; // don't count time in the keyboard
    }

    const u64 now = armGetSystemTick();
    io.DeltaTime = ImMax((float)(armTicksToNs(now - bd->LastTick) * 1e-9), 1e-6f);
    bd->LastTick = now;

    UpdateDisplaySize(bd);
    HidTouchScreenState touch = {};
    hidGetTouchScreenStates(&touch, 1);
    if (bd->Info.EnableJoyConMouse)
        UpdatePointer(bd, touch.count > 0);
    UpdateTouch(bd, touch);
    if (touch.count == 0 && bd->Pointer.buttons_cur == 0)
        bd->PressIgnored = false;
    UpdateGamepad(bd);
    return rc;
}

Result ImGui_ImplOunce_AddSharedFonts(float size_pixels)
{
    ImGui_ImplOunce_Data* bd = GetBackendData();
    if (!bd->SharedFonts)
    {
        const Result rc = plInitialize(PlServiceType_User);
        if (R_FAILED(rc))
            return rc;
        bd->SharedFonts = true;
    }

    static const PlSharedFontType types[] =
    {
        PlSharedFontType_Standard, PlSharedFontType_NintendoExt, PlSharedFontType_ChineseSimplified,
        PlSharedFontType_ExtChineseSimplified, PlSharedFontType_ChineseTraditional, PlSharedFontType_KO,
    };
    PlFontData fonts[IM_ARRAYSIZE(types)];
    for (int i = 0; i < IM_ARRAYSIZE(types); i++)
    {
        const Result rc = plGetSharedFontByType(&fonts[i], types[i]);
        if (R_FAILED(rc))
            return rc;
    }
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    ImFormatString(config.Name, IM_ARRAYSIZE(config.Name), "Nintendo shared font");
    for (const PlFontData& font : fonts)
    {
        ImGui::GetIO().Fonts->AddFontFromMemoryTTF(font.address, (int)font.size, size_pixels, &config);
        config.MergeMode = true;
    }
    return 0;
}

#endif
