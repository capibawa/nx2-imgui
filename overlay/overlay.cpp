#include "overlay.h"
#include "control.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "input.h"
#include "raster.h"
#include "screen.h"
#include "system.h"
#include <kaihen/plugin.h>
#include <string.h>

#if IMGUI_VERSION_NUM < 19310
#error "dear imgui 1.93.1 or later is required"
#endif

extern "C"
{
    u32 __nx_applet_type = AppletType_None;
    size_t __nx_heap_size = 0x1000000;
    void __appInit() {}
    void __appExit() {}
}

static constexpr u64 FrameNs = 16666667;
static constexpr u64 IdleNs = 33333333;
static constexpr u64 BufferPollNs = 2000000;
static constexpr u64 StartupNs = 30000000000;
static constexpr u64 GameCheckMs = 250;
static constexpr u64 GameGoneMs = 1000;   // a single check can fail while the game still runs
static constexpr u64 FocusCheckMs = 1000;
static constexpr u64 ModeCheckMs = 1000;
static constexpr u64 HudIntervalMs = 500;
static constexpr u64 DockSettleMs = 2000; // for the system to set up the new screen
static constexpr u64 RetryMs = 5000;
static constexpr u64 CaptureMs = 600;     // screenshots don't work while the layer is shown
static constexpr u64 BufferWaitMs = 100;
static constexpr int MaxFailedPresents = 5;
static constexpr float StickDeadZone = 0.25f;

enum View
{
    View_None,
    View_Hud,
    View_Menu,
};

struct Timing
{
    float Ui, Draw, Present; // ms
};

struct TimingSum
{
    Timing Sum, Max;
    int    Count;

    void Add(const Timing& t)
    {
        Sum = { Sum.Ui + t.Ui, Sum.Draw + t.Draw, Sum.Present + t.Present };
        Max = { ImMax(Max.Ui, t.Ui), ImMax(Max.Draw, t.Draw), ImMax(Max.Present, t.Present) };
        Count++;
    }
    Timing Average() const
    {
        const float n = (float)ImMax(Count, 1);
        return { Sum.Ui / n, Sum.Draw / n, Sum.Present / n };
    }
};

// what is running below the overlay
struct GameWatch
{
    RunningPrograms Programs;
    bool            InFront;
    u64             SeenAt, CheckAt, FocusCheckAt;

    void Update(u64 now)
    {
        if (now >= CheckAt)
        {
            CheckAt = now + GameCheckMs;
            const RunningPrograms found = System_FindPrograms();
            if (found.Game != 0)
                SeenAt = now;
            if (found.Game != 0 || now - SeenAt >= GameGoneMs)
                Programs.Game = found.Game;
            Programs.Home = found.Home;
        }
        if (now >= FocusCheckAt)
        {
            FocusCheckAt = now + FocusCheckMs;
            InFront = System_IsGameInFront();
        }
    }
    bool IsPlaying() const { return Programs.Game != 0 && InFront; }
    u64 InFrontPid() const { return IsPlaying() ? Programs.Game : Programs.Home; }
};

struct Overlay
{
    OverlayInfo   Info;
    OverlayStatus Status;
    bool          StopRequested, HudOff;
    GameWatch     Game;
    MenuControl   Menu;
    HudGate       Hud;
    View          Shown;
    bool          GameBlocked;
    u64           BlockAt;

    // since it was opened
    u64           GamePid;
    RasterContent Buffers[ScreenBufferCount];
    RasterContent OnScreen;
    bool          HasPicture;
    int           FailedPresents;
    u64           LastTick, DrawAt, BufferWaitSince, CaptureUntil, ModeCheckAt;
    TimingSum     Session, Second;
    u64           SecondStart;

    u64           OpenAfter;
    Result        OpenError;
};

static Overlay g_Overlay;

static u64 NowNs() { return armTicksToNs(armGetSystemTick()); }
static u64 NowMs() { return NowNs() / 1000000; }
static bool IsHudOn(const Overlay& o) { return o.Info.DrawHud != nullptr && !o.HudOff; }

static void InitImGui()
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
    io.BackendPlatformName = "nx2-imgui-overlay";
    io.BackendRendererName = "nx2-imgui-raster";
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
    ImFontConfig font;
    font.SizePixels = 20.0f;
    io.Fonts->AddFontDefaultVector(&font);
    ImGuiStyle& style = ImGui::GetStyle();
    style.TouchExtraPadding = ImVec2(4, 4);
    // text is quicker to blend on top of solid colors
    style.Colors[ImGuiCol_WindowBg].w = 1.0f;
    style.Colors[ImGuiCol_PopupBg].w = 1.0f;
}

static Result Open(Overlay& o)
{
    const u64 start = NowNs();
    OverlayStatus status = {};
    Result rc = System_IsHandheld(&status.Handheld);
    if (R_SUCCEEDED(rc))
    {
        // handheld, the layer is turned by 90 degrees and stretched, so a square looks best
        status.Width = status.Handheld ? 1080 : 1280;
        status.Height = status.Handheld ? 1080 : 720;
        rc = Screen_Open(status.Width, status.Height);
    }
    if (R_FAILED(rc))
    {
        if (rc != o.OpenError)
            Overlay_Log("can't open the overlay: 0x%x. is another one running?", rc);
        o.OpenError = rc;
        return rc;
    }
    o.OpenError = 0;
    // after the buffers, which need one large block
    if (ImGui::GetCurrentContext() == nullptr)
        InitImGui();

    o.GamePid = status.GamePid = o.Game.Programs.Game;
    o.Status = status;
    memset(o.Buffers, 0, sizeof(o.Buffers));
    memset(&o.OnScreen, 0, sizeof(o.OnScreen));
    o.HasPicture = false;
    o.FailedPresents = 0;
    o.LastTick = armGetSystemTick();
    o.DrawAt = o.BufferWaitSince = o.CaptureUntil = 0;
    o.ModeCheckAt = NowMs() + ModeCheckMs;
    o.Session = o.Second = {};
    o.SecondStart = NowMs();
    Overlay_Log("open: %s, game %lu%s, took %.1f ms", status.Handheld ? "handheld" : "docked", o.GamePid,
        o.GamePid != 0 && !o.Game.InFront ? " behind the home menu" : "", (NowNs() - start) / 1e6);
    return 0;
}

static void Close(Overlay& o, const char* reason)
{
    // or the last picture can flash up the next time
    ScreenBuffer buffer;
    (void)Screen_GetBuffer(&buffer);
    memset(buffer.Pixels, 0, (size_t)buffer.Stride * buffer.Height * sizeof(u32));
    armDCacheFlush(buffer.Pixels, (size_t)buffer.Stride * buffer.Height * sizeof(u32));
    (void)Screen_Present();
    Screen_Close();
    o.BufferWaitSince = 0;

    ImGuiIO& io = ImGui::GetIO();
    io.ClearEventsQueue();
    io.ClearInputKeys();
    io.ClearInputMouse();
    const Timing average = o.Session.Average(), max = o.Session.Max;
    Overlay_Log("close: %s. %d pictures, average/max ms: ui %.2f/%.2f, draw %.2f/%.2f, present %.2f/%.2f", reason, o.Session.Count,
        average.Ui, max.Ui, average.Draw, max.Draw, average.Present, max.Present);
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

    static bool was_touching;
    if (in.Touching || was_touching)
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    if (in.Touching)
        io.AddMousePosEvent(in.TouchX, in.TouchY);
    io.AddMouseButtonEvent(0, in.Touching);
    if (was_touching && !in.Touching)
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    was_touching = in.Touching;
}

static void UpdateStatus(Overlay& o, u64 now)
{
    if (now - o.SecondStart < 1000)
        return;
    const Timing average = o.Second.Average();
    o.Status.Redraws = o.Second.Count * 1000.0f / (now - o.SecondStart);
    o.Status.UiMs = average.Ui;
    o.Status.DrawMs = average.Draw;
    o.Status.PresentMs = average.Present;
    o.Second = {};
    o.SecondStart = now;
}

static void UpdateUi(Overlay& o, View view, const InputState& in)
{
    const u64 tick = armGetSystemTick();
    ImGui::GetIO().DeltaTime = ImMax(armTicksToNs(tick - o.LastTick) / 1e9f, 0.0001f);
    o.LastTick = tick;
    SendInput(in);
    ImGui::NewFrame();
    if (IsHudOn(o) && o.GamePid != 0)
        o.Info.DrawHud();
    if (view == View_Menu)
        o.Info.DrawMenu();
    ImGui::Render();
    Raster_UpdateTextures();
}

static void FlushChanges(const ScreenBuffer& buffer, const RasterChanges& changes)
{
    for (int y = 0; y < buffer.Height; y++)
        if (const int tile = y / RasterTileSize; changes.X0[tile] < changes.X1[tile])
            armDCacheFlush(buffer.Pixels + (size_t)y * buffer.Stride + changes.X0[tile], (changes.X1[tile] - changes.X0[tile]) * sizeof(u32));
}

// false if it has to be tried again soon
static bool Draw(Overlay& o, View view, const InputState& in)
{
    const u64 start = NowNs(), now = start / 1000000;
    ScreenBuffer buffer;
    if (!Screen_GetBuffer(&buffer))
    {
        if (o.BufferWaitSince == 0)
            o.BufferWaitSince = now;
        // it can get stuck, so don't wait forever
        if (now - o.BufferWaitSince < BufferWaitMs)
            return false;
    }
    o.BufferWaitSince = 0;

    UpdateStatus(o, now);
    UpdateUi(o, view, in);
    const u64 ui_done = NowNs();

    const RasterTarget target = { buffer.Pixels, buffer.Width, buffer.Height, buffer.Stride, o.Status.Handheld };
    static RasterContent content; // too large for the stack
    Raster_GetContent(target, ImGui::GetDrawData(), &content);
    if (o.HasPicture && content == o.OnScreen)
        return true;
    FlushChanges(buffer, Raster_Draw(target, ImGui::GetDrawData(), o.Buffers[buffer.Index], content));
    o.Buffers[buffer.Index] = content;
    const u64 draw_done = NowNs();

    const Result rc = Screen_Present();
    if (R_SUCCEEDED(rc))
    {
        o.OnScreen = content;
        o.HasPicture = true;
        o.FailedPresents = 0;
    }
    else if (o.FailedPresents++ == 0)
        Overlay_Log("can't show a picture: 0x%x", rc);
    const u64 present_done = NowNs();
    const Timing timing = { (ui_done - start) / 1e6f, (draw_done - ui_done) / 1e6f, (present_done - draw_done) / 1e6f };
    o.Session.Add(timing);
    o.Second.Add(timing);
    return R_SUCCEEDED(rc);
}

// returns why the overlay has to close, or null
static const char* ShowLayer(Overlay& o, u64 now)
{
    if (o.FailedPresents >= MaxFailedPresents)
    {
        o.OpenAfter = now + RetryMs;
        return "the screen stopped taking pictures";
    }
    if (!o.HasPicture || now < o.CaptureUntil)
    {
        Screen_Hide();
        return nullptr;
    }
    if (const Result rc = Screen_Show(o.Game.InFrontPid()); R_FAILED(rc))
    {
        Overlay_Log("can't show the layer: 0x%x", rc);
        o.OpenAfter = now + RetryMs;
        return "the system doesn't show the layer";
    }
    return nullptr;
}

// returns why the overlay has to close, or null
static const char* CheckSystem(Overlay& o, u64 now)
{
    if (o.Game.Programs.Game != o.GamePid)
        return "a game started or ended";
    if (now < o.ModeCheckAt)
        return nullptr;
    o.ModeCheckAt = now + ModeCheckMs;
    bool handheld = o.Status.Handheld;
    if (const Result rc = System_IsHandheld(&handheld); R_FAILED(rc))
        Overlay_Log("can't read the screen mode: 0x%x", rc);
    if (handheld == o.Status.Handheld)
        return nullptr;
    o.OpenAfter = now + DockSettleMs;
    return "docked or undocked";
}

static View FindView(Overlay& o, const InputState& in, u64 now)
{
    const bool combo = o.Info.MenuCombo != 0 && (in.Buttons & o.Info.MenuCombo) == o.Info.MenuCombo;
    o.Menu.Update({ combo, in.Buttons != 0 || in.Touching, in.Home || in.Power });
    if (IsHudOn(o) || o.Menu.Open || o.Shown != View_None)
    {
        const u64 last_game = o.Game.Programs.Game;
        o.Game.Update(now);
        // a new game needs a moment until it has something to show
        if (o.Game.Programs.Game != last_game)
            o.Hud.Hide(now);
    }
    o.Hud.Update({ now, in.Home, in.Power, (in.Buttons & HidNpadButton_B) != 0, in.Touching, in.TouchX, o.Game.IsPlaying(), o.Menu.Open });
    if (o.Menu.Open)
        return View_Menu;
    return IsHudOn(o) && o.Hud.Visible ? View_Hud : View_None;
}

static bool TryOpen(Overlay& o, View view, u64 now)
{
    if (now < o.OpenAfter)
        return false;
    if (R_SUCCEEDED(Open(o)))
        return true;
    // the hud tries again by itself
    if (view == View_Hud)
        o.OpenAfter = now + RetryMs;
    return false;
}

static void UpdateView(Overlay& o, View view, const InputState& in, u64 now)
{
    const char* close_reason = nullptr;
    if (o.Shown != View_None)
        close_reason = view == View_None ? (o.Shown == View_Menu ? "buttons" : "hidden") : CheckSystem(o, now);
    else if (view != View_None && !TryOpen(o, view, now))
    {
        o.Menu.Close();
        return;
    }

    if (close_reason == nullptr && view != View_None)
    {
        if (view != o.Shown || view == View_Menu || now >= o.DrawAt)
        {
            const bool drawn = Draw(o, view, o.Menu.PassInput ? in : InputState{});
            o.DrawAt = drawn ? now + (o.Info.HudIntervalMs != 0 ? o.Info.HudIntervalMs : HudIntervalMs) : 0;
        }
        if (in.Capture)
            o.CaptureUntil = now + CaptureMs;
        close_reason = ShowLayer(o, now);
    }
    if (close_reason != nullptr)
    {
        Close(o, close_reason);
        o.Menu.Close();
        o.Hud.Hide(now);
        view = View_None;
    }
    o.Shown = view;
}

static void UpdateBlocking(Overlay& o, u64 now)
{
    const bool block = o.Shown == View_Menu || (o.GameBlocked && o.Menu.BlockGame);
    if (block != o.GameBlocked || (o.Shown == View_Menu && now >= o.BlockAt))
    {
        Input_Block(block);
        o.BlockAt = now + GameCheckMs;
    }
    o.GameBlocked = block;
}

static void RunLoop(Overlay& o)
{
    while (!o.StopRequested)
    {
        const u64 start = NowNs(), now = start / 1000000;
        const InputState in = Input_Read();
        UpdateView(o, FindView(o, in, now), in, now);
        UpdateBlocking(o, now);

        const u64 interval = o.Shown == View_Menu ? FrameNs : IdleNs;
        const u64 spent = NowNs() - start;
        if (o.BufferWaitSince != 0)
            svcSleepThread(BufferPollNs);
        else
            svcSleepThread(spent + 1000000 < interval ? interval - spent : 1000000);
    }
    if (o.Shown != View_None)
        Close(o, "stopped");
    if (o.GameBlocked)
        Input_Block(false);
}

Result Overlay_Run(const OverlayInfo& info)
{
    Overlay& o = g_Overlay;
    o.Info = info;
    Log_SetName(info.Name);
    Handle ready = INVALID_HANDLE;
    Result rc = pluginRuntimeInitialize(&ready);
    if (R_FAILED(rc))
        return rc;
    // the console waits for this. it's still starting, so don't touch the screen or the sd card yet
    svcSignalEvent(ready);
    rc = Input_Init();
    if (R_SUCCEEDED(rc))
    {
        RunLoop(o);
        Input_Exit();
        Overlay_Log("stopped");
    }
    else
    {
        svcSleepThread(StartupNs);
        Overlay_Log("can't read input: 0x%x", rc);
    }
    Log_Exit();
    pluginRuntimeExit();
    return rc;
}

void Overlay_Stop() { g_Overlay.StopRequested = true; }
void Overlay_SetHudShown(bool shown) { g_Overlay.HudOff = !shown; }
bool Overlay_IsHudShown() { return !g_Overlay.HudOff; }
const OverlayStatus& Overlay_GetStatus() { return g_Overlay.Status; }
