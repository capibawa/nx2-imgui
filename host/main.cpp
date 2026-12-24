// shows the windows of all plugins on one layer

#include "control.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "input.h"
#include "log.h"
#include "plugins.h"
#include "raster.h"
#include "screen.h"
#include "system.h"
#include "theme.h"
#include "ui.h"
#include <algorithm>
#include <kaihen/plugin.h>
#include <string.h>

extern "C"
{
    u32 __nx_applet_type = AppletType_None;
    size_t __nx_heap_size = 0x2000000;
    void __appInit() {}
    void __appExit() {}
}

static constexpr u64 MenuCombo = HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Minus;
static constexpr u64 ChatHoldMs = 275;    // and the 225 ms before in.Chat. a tap opens gamechat
static constexpr u64 FrameNs = 16666667;
static constexpr u64 IdleNs = 33333333;
static constexpr u64 BufferPollNs = 2000000;
static constexpr u64 MinWaitNs = 1000000;
static constexpr u64 GameCheckMs = 250;
static constexpr u64 GameGoneMs = 1000;   // a single check can fail while the game still runs
static constexpr u64 FocusCheckMs = 1000;
static constexpr u64 ModeCheckMs = 1000;
static constexpr u64 DockSettleMs = 2000; // for the system to set up the new screen
static constexpr u64 RetryMs = 5000;
static constexpr u64 CaptureMs = 600;     // screenshots don't work while the layer is shown
static constexpr u64 BufferWaitMs = 100;
static constexpr u64 MenuWaitMs = 500;     // then it says that it waits for the plugin
static constexpr u64 IdleCheckMs = 1000;   // for changes in plugins that aren't on screen
static constexpr int MaxFailedPresents = 5;
static constexpr float ListWidth = 420, ListButtonHeight = 44, ShownButtons = 10.5f; // half of one shows that there are more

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
    SystemFocus     Focus;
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
            Focus = System_FindFocus();
        }
    }
    bool IsPlaying() const { return Programs.Game != 0 && Focus.Game; }
    u64 InFrontPid() const { return IsPlaying() ? Programs.Game : Programs.Home; }
};

struct Host
{
    OverlayStatus Status;
    GameWatch     Game;
    MenuControl   Menu;
    u64           ChatHeldAt; // if it stays down
    Plugin*       MenuPlugin; // the one whose menu is open, null for the list
    u64           MenuAt;     // when it was chosen
    PluginPicture OwnPicture; // the list, or that it waits for the plugin
    bool          IsOwnShown;
    HudGate       Hud;
    View          Shown;
    bool          GameBlocked;
    u64           BlockAt;

    // since the layer was opened
    RasterContent Pixels, Buffers[ScreenBufferCount];
    RasterContent OnScreen;
    bool          HasPicture, NeedsDraw;
    int           FailedPresents;
    u64           AskedAtNs, BufferWaitSince, CaptureUntil, ModeCheckAt;
    TimingSum     Session, Second;
    u64           SecondStart;

    u64           OpenAfter;
    Result        OpenError;
};

static Host g_Host;

static u64 NowNs() { return armTicksToNs(armGetSystemTick()); }
static u64 NowMs() { return NowNs() / 1000000; }

static bool IsHudOn(const Plugin& plugin) { return plugin.IsConnected() && plugin.Info.HasHud && plugin.HudShown; }

// it belongs on top of what is in front now
static bool FitsHud(const Host& h, const Plugin& plugin)
{
    return IsHudOn(plugin) && (h.Game.IsPlaying() || (plugin.Info.HudOutsideGames && h.Game.Focus.Unlocked));
}

// tells each plugin's slot what should be on screen
static void SetWanted(Host& h)
{
    for (Plugin& plugin : g_Plugins)
    {
        const PluginContent wanted = { h.Shown == View_Menu && h.MenuPlugin == &plugin, h.Shown != View_None && FitsHud(h, plugin) };
        if (wanted == plugin.Wanted)
            continue;
        // the picture it has shows something else
        h.NeedsDraw |= plugin.IsShown();
        plugin.HasPicture = false;
        plugin.InputCount = 0;
        plugin.Opened |= (wanted.Menu && !plugin.Wanted.Menu) || (wanted.Hud && plugin.Wanted.IsEmpty());
        plugin.Wanted = wanted;
        plugin.DrawAt = 0;
    }
}

static Result Open(Host& h)
{
    const u64 start = NowNs();
    OverlayStatus status = {};
    Result rc = System_IsHandheld(&status.Handheld);
    if (R_SUCCEEDED(rc))
    {
        status.Width = ScreenWidth;
        status.Height = ScreenHeight;
        rc = Screen_Open();
    }
    if (R_FAILED(rc))
    {
        if (rc != h.OpenError)
            Overlay_Log("can't open the overlay: 0x%x. is another one, like Ultrahand, running?", rc);
        h.OpenError = rc;
        return rc;
    }
    h.OpenError = 0;
    static bool logged_problems;
    if (!logged_problems)
        Input_LogProblems();
    logged_problems = true;
    status.GamePid = h.Game.Programs.Game;
    h.Status = status;
    memset(&h.Pixels, 0, sizeof(h.Pixels));
    memset(h.Buffers, 0, sizeof(h.Buffers));
    memset(&h.OnScreen, 0, sizeof(h.OnScreen));
    h.HasPicture = false;
    h.NeedsDraw = true;
    h.FailedPresents = 0;
    h.BufferWaitSince = h.CaptureUntil = 0;
    h.ModeCheckAt = NowMs() + ModeCheckMs;
    h.Session = h.Second = {};
    h.SecondStart = NowMs();
    Overlay_Log("open: %s, game %lu%s, took %.1f ms", status.Handheld ? "handheld" : "docked", status.GamePid,
        status.GamePid != 0 && !h.Game.Focus.Game ? " behind the home menu" : "", (NowNs() - start) / 1e6);
    return 0;
}

static void Close(Host& h, const char* reason)
{
    // or the last picture can flash up the next time
    ScreenBuffer buffer;
    (void)Screen_GetBuffer(&buffer);
    memset(buffer.Pixels, 0, (size_t)ScreenWidth * ScreenHeight * sizeof(u32));
    Screen_Copy(0, 0, ScreenWidth, ScreenHeight);
    (void)Screen_Present();
    Screen_Close();
    h.BufferWaitSince = 0;
    h.Shown = View_None;
    SetWanted(h);

    const Timing average = h.Session.Average(), max = h.Session.Max;
    Overlay_Log("close: %s. %d pictures, average/max ms: ui %.2f/%.2f, draw %.2f/%.2f, present %.2f/%.2f", reason, h.Session.Count,
        average.Ui, max.Ui, average.Draw, max.Draw, average.Present, max.Present);
}

static void UpdateStatus(Host& h, u64 now)
{
    if (now - h.SecondStart < 1000)
        return;
    const Timing average = h.Second.Average();
    h.Status.Redraws = h.Second.Count * 1000.0f / (now - h.SecondStart);
    h.Status.UiMs = average.Ui;
    h.Status.DrawMs = average.Draw;
    h.Status.PresentMs = average.Present;
    h.Second = {};
    h.SecondStart = now;
}

static void CopyChanges(const RasterChanges& changes)
{
    for (int y = 0; y < ScreenHeight; y += RasterTileSize)
        if (const int tile = y / RasterTileSize; changes.X0[tile] < changes.X1[tile])
            Screen_Copy(changes.X0[tile], y, changes.X1[tile], ImMin(y + RasterTileSize, ScreenHeight));
}

// from back to front
static RasterScene GetScene(const Host& h)
{
    static ImVector<RasterBatch> batches;
    batches.resize(0);
    const auto add = [&](const PluginPicture& picture)
    {
        const RasterScene scene = picture.GetScene();
        for (int i = 0; i < scene.Count; i++)
            batches.push_back(scene.Batches[i]);
    };
    for (const Plugin& plugin : g_Plugins)
        if (plugin.IsShown() && !plugin.Wanted.Menu)
            add(plugin.Picture);
    if (h.MenuPlugin != nullptr && h.MenuPlugin->Wanted.Menu && h.MenuPlugin->IsShown())
        add(h.MenuPlugin->Picture);
    else if (h.IsOwnShown)
        add(h.OwnPicture);
    return { batches.Data, batches.Size };
}

// false if it has to be tried again soon
static bool Draw(Host& h)
{
    h.NeedsDraw |= Plugins_TakeChanges();
    if (!h.NeedsDraw)
        return true;
    const u64 start = NowNs(), now = start / 1000000;
    ScreenBuffer buffer;
    if (!Screen_GetBuffer(&buffer))
    {
        if (h.BufferWaitSince == 0)
            h.BufferWaitSince = now;
        // it can get stuck, so don't wait forever
        if (now - h.BufferWaitSince < BufferWaitMs)
            return false;
    }
    h.BufferWaitSince = 0;
    h.NeedsDraw = false;

    const RasterTarget target = { buffer.Pixels, ScreenWidth, ScreenHeight };
    const RasterScene scene = GetScene(h);
    static RasterContent content; // too large for the stack
    Raster_GetContent(target, scene, &content);
    if (h.HasPicture && content == h.OnScreen)
        return true;
    Raster_Draw(target, scene, h.Pixels, content);
    h.Pixels = content;
    // the buffer can be more than one picture behind
    CopyChanges(Raster_FindChanges(target, h.Buffers[buffer.Index], content));
    h.Buffers[buffer.Index] = content;
    const u64 draw_done = NowNs();

    const Result rc = Screen_Present();
    if (R_SUCCEEDED(rc))
    {
        h.OnScreen = content;
        h.HasPicture = true;
        h.FailedPresents = 0;
    }
    else
    {
        if (h.FailedPresents++ == 0)
            Overlay_Log("can't show a picture: 0x%x", rc);
        h.NeedsDraw = true;
    }
    const u64 present_done = NowNs();
    const Timing timing = { (start - h.AskedAtNs) / 1e6f, (draw_done - start) / 1e6f, (present_done - draw_done) / 1e6f };
    h.Session.Add(timing);
    h.Second.Add(timing);
    return R_SUCCEEDED(rc);
}

// returns why the overlay has to close, or null
static const char* ShowLayer(Host& h, u64 now)
{
    if (h.FailedPresents >= MaxFailedPresents)
    {
        h.OpenAfter = now + RetryMs;
        return "the screen stopped taking pictures";
    }
    if (!h.HasPicture || now < h.CaptureUntil)
    {
        Screen_Hide();
        return nullptr;
    }
    if (const Result rc = Screen_Show(h.Game.InFrontPid()); R_FAILED(rc))
    {
        Overlay_Log("can't show the layer: 0x%x", rc);
        h.OpenAfter = now + RetryMs;
        return "the system doesn't show the layer";
    }
    return nullptr;
}

// returns why the overlay has to close, or null
static const char* CheckSystem(Host& h, u64 now)
{
    if (h.Game.Programs.Game != h.Status.GamePid)
        return "a game started or ended";
    if (now < h.ModeCheckAt)
        return nullptr;
    h.ModeCheckAt = now + ModeCheckMs;
    bool handheld = h.Status.Handheld;
    if (const Result rc = System_IsHandheld(&handheld); R_FAILED(rc))
        Overlay_Log("can't read the screen mode: 0x%x", rc);
    if (handheld == h.Status.Handheld)
        return nullptr;
    h.OpenAfter = now + DockSettleMs;
    return "docked or undocked";
}

static View FindView(Host& h, const InputState& in, u64 now)
{
    if (!in.Chat)
        h.ChatHeldAt = now + ChatHoldMs;
    h.Menu.Update({ (in.Buttons & MenuCombo) == MenuCombo || now >= h.ChatHeldAt, in.Buttons != 0 || in.Touching, in.Home || in.Power });
    // the plugin was stopped
    if (h.MenuPlugin != nullptr && !h.MenuPlugin->IsConnected())
    {
        h.MenuPlugin = nullptr;
        h.Menu.Close();
    }
    if (std::any_of(g_Plugins, g_Plugins + MaxPlugins, IsHudOn) || h.Menu.Open || h.Shown != View_None)
    {
        const u64 last_game = h.Game.Programs.Game;
        h.Game.Update(now);
        // a new game needs a moment until it has something to show
        if (h.Game.Programs.Game != last_game)
            h.Hud.Hide(now);
    }
    h.Hud.Update({ now, in.Home, in.Power, (in.Buttons & HidNpadButton_B) != 0, in.Touching, in.TouchX, h.Menu.Open });
    if (h.Menu.Open)
        return View_Menu;
    const bool has_hud = std::any_of(g_Plugins, g_Plugins + MaxPlugins, [&](const Plugin& plugin) { return FitsHud(h, plugin); });
    return has_hud && h.Hud.Visible ? View_Hud : View_None;
}

static bool TryOpen(Host& h, View view, u64 now)
{
    if (now < h.OpenAfter)
        return false;
    if (R_SUCCEEDED(Open(h)))
        return true;
    // the hud tries again by itself
    if (view == View_Hud)
        h.OpenAfter = now + RetryMs;
    return false;
}

static void CloseAll(Host& h, const char* reason, u64 now)
{
    Close(h, reason);
    h.Menu.Close();
    h.Hud.Hide(now);
}

static bool HasMenu(const Plugin& plugin) { return plugin.IsConnected() && plugin.Info.HasMenu; }

// if there is only one, it opens without the list
static Plugin* FindOnlyMenu()
{
    Plugin* found = nullptr;
    for (Plugin& plugin : g_Plugins)
        if (HasMenu(plugin))
        {
            if (found != nullptr)
                return nullptr;
            found = &plugin;
        }
    return found;
}

// opens or closes the layer
static void UpdateView(Host& h, View view, u64 now)
{
    const char* close_reason = nullptr;
    if (h.Shown != View_None)
        close_reason = view == View_None ? (h.Shown == View_Menu ? "buttons" : "hidden") : CheckSystem(h, now);
    else if (view != View_None && !TryOpen(h, view, now))
    {
        h.Menu.Close();
        return;
    }
    if (close_reason != nullptr)
    {
        CloseAll(h, close_reason, now);
        return;
    }
    if (view == View_Menu && h.Shown != View_Menu)
    {
        h.MenuPlugin = FindOnlyMenu();
        h.MenuAt = now;
        if (ImGui::GetCurrentContext() != nullptr)
            Ui_Reopen();
    }
    h.NeedsDraw |= view != h.Shown;
    h.Shown = view;
}

static bool DrawListButton(const Plugin& plugin, float width)
{
    ImGui::PushID(&plugin);
    const bool chosen = ImGui::Button(plugin.Info.Name, ImVec2(width, ListButtonHeight)) && !WasDragged();
    ImGui::PopID();
    DragList();
    const float size = ImGui::GetFontSize();
    const ImVec2 end = ImGui::GetItemRectMax();
    ImGui::RenderArrow(ImGui::GetWindowDrawList(), ImVec2(end.x - Gap - size, end.y - (ListButtonHeight + size) / 2), DimColor, ImGuiDir_Right);
    return chosen;
}

static void DrawList(Host& h, u64 now)
{
    const int count = (int)std::count_if(g_Plugins, g_Plugins + MaxPlugins, HasMenu);
    if (count == 0)
    {
        ImGui::Text("No plugin with a menu is running");
        return;
    }
    ImGui::Text("Open a menu");
    const float spacing = ImGui::GetStyle().ItemSpacing.y;
    ImGui::BeginChild("list", ImVec2(ListWidth, std::min((float)count, ShownButtons) * (ListButtonHeight + spacing) - spacing), ImGuiChildFlags_NavFlattened);
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0, 0.5f));
    bool is_first = true;
    for (Plugin& plugin : g_Plugins)
    {
        if (!HasMenu(plugin))
            continue;
        if (DrawListButton(plugin, ListWidth - GetScrollbarSpace(count, ShownButtons)))
        {
            h.MenuPlugin = &plugin;
            h.MenuAt = now;
            h.Menu.HoldInput();
        }
        if (is_first)
            ImGui::SetItemDefaultFocus();
        is_first = false;
    }
    ImGui::PopStyleVar();
    ImGui::EndChild();
}

static void DrawOwnMenu(Host& h, const InputState& in, u64 now)
{
    if (ImGui::GetCurrentContext() == nullptr)
        Ui_Init();
    Ui_Draw(in, h.Status, [&]
    {
        PushTheme();
        ImGui::SetNextWindowPos(ImVec2(640, 360), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowContentSize(ImVec2(ListWidth, 0));
        ImGui::Begin("nx2-imgui", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);
        AlignFirstText();
        if (h.MenuPlugin == nullptr)
            DrawList(h, now);
        else
            ImGui::Text("Waiting for %s", h.MenuPlugin->Info.Name);
        ImGui::End();
        PopTheme();
    });
    alignas(4) static u8 memory[LinkMemorySize];
    if (const char* error = h.OwnPicture.Read(memory, Picture_Write(memory, sizeof(memory))))
    {
        Overlay_Log("can't show the menu, %s", error);
        h.Menu.Close();
    }
    h.NeedsDraw = true;
}

// a plugin can take longer for a picture than a button is pressed, so it gets all changes one after another
static void AddInput(Plugin& plugin, const InputState& in)
{
    const InputState* last = plugin.InputCount > 0 ? &plugin.Inputs[plugin.InputCount - 1] : nullptr;
    const bool changed = last == nullptr || in.Buttons != last->Buttons || in.Touching != last->Touching;
    if (changed && plugin.InputCount < MaxInputs)
        plugin.InputCount++;
    plugin.Inputs[plugin.InputCount - 1] = in;
}

static InputState TakeInput(Plugin& plugin)
{
    const InputState in = plugin.Inputs[0];
    std::copy(plugin.Inputs + 1, plugin.Inputs + plugin.InputCount, plugin.Inputs);
    plugin.InputCount--;
    return in;
}

// asks the plugins for new pictures, and those that are not on screen if something changed
static void AskPlugins(Host& h, const InputState& in, u64 now)
{
    h.AskedAtNs = NowNs();
    const bool was_own_shown = h.IsOwnShown;
    h.IsOwnShown = h.Shown == View_Menu && (h.MenuPlugin == nullptr || (!h.MenuPlugin->IsShown() && now - h.MenuAt >= MenuWaitMs));
    h.NeedsDraw |= h.IsOwnShown != was_own_shown;
    if (h.IsOwnShown)
        DrawOwnMenu(h, h.Menu.PassInput ? in : InputState{}, now);
    SetWanted(h);
    for (Plugin& plugin : g_Plugins)
    {
        if (plugin.Wanted.Menu)
            AddInput(plugin, h.Menu.PassInput ? in : InputState{});
        if (plugin.State != PluginState_Waiting || (!plugin.Wanted.Menu && now < plugin.DrawAt))
            continue;
        plugin.DrawAt = now + (plugin.Wanted.IsEmpty() ? IdleCheckMs : plugin.Info.HudIntervalMs);
        LinkRequest request = {};
        request.Input = plugin.Wanted.Menu ? TakeInput(plugin) : InputState{};
        request.Status = h.Status;
        request.Menu = plugin.Wanted.Menu;
        request.Hud = plugin.Wanted.Hud;
        request.Opened = plugin.Opened;
        plugin.Opened = false;
        Plugins_Ask(plugin, request);
    }
}

static void UpdateBlocking(Host& h, u64 now)
{
    const bool block = h.Shown == View_Menu || (h.GameBlocked && h.Menu.BlockGame);
    if (block != h.GameBlocked || (h.Shown == View_Menu && now >= h.BlockAt))
    {
        Input_Block(block);
        h.BlockAt = now + GameCheckMs;
    }
    h.GameBlocked = block;
}

static void WaitAndDraw(Host& h, u64 deadline)
{
    bool drawn = h.Shown == View_None;
    do
    {
        // a plugin that takes longer keeps its last picture
        if (!drawn && !Plugins_AreDrawing())
            drawn = Draw(h);
        const u64 now = NowNs();
        const u64 left = now + MinWaitNs < deadline ? deadline - now : MinWaitNs;
        Plugins_Wait(h.BufferWaitSince != 0 ? ImMin(left, BufferPollNs) : left);
    } while (NowNs() < deadline);
    if (!drawn)
        Draw(h);
}

static void RunLoop(Host& h)
{
    while (!Plugins_IsExitRequested())
    {
        const u64 start = NowNs(), now = start / 1000000;
        const InputState in = Input_Read();
        UpdateView(h, FindView(h, in, now), now);
        UpdateBlocking(h, now);
        if (h.Shown != View_None)
        {
            if (in.Capture)
                h.CaptureUntil = now + CaptureMs;
            if (const char* reason = ShowLayer(h, now))
                CloseAll(h, reason, now);
        }
        if (h.Shown != View_None)
            UpdateStatus(h, now);
        AskPlugins(h, in, now);
        WaitAndDraw(h, start + (h.Shown == View_Menu ? FrameNs : IdleNs));
    }
    if (h.Shown != View_None)
        Close(h, "stopped");
    if (h.GameBlocked)
        Input_Block(false);
}

int main()
{
    Log_SetName("nx2-imgui");
    Handle ready, control;
    Result rc = pluginRuntimeInitializeWithService(&ready, &control);
    if (R_FAILED(rc))
        return rc;
    const u64 log_after = NowNs() + LogSafeNs;
    rc = Plugins_Init(control);
    if (R_FAILED(rc))
    {
        pluginRuntimeExit();
        return rc;
    }
    // the console waits for this. it's still starting, so don't touch the screen or the sd card yet
    svcSignalEvent(ready);
    rc = Input_Init();
    if (R_SUCCEEDED(rc))
    {
        RunLoop(g_Host);
        Input_Exit();
        Overlay_Log("stopped");
    }
    else
    {
        while (NowNs() < log_after)
            Plugins_Wait(IdleNs);
        Overlay_Log("can't read input: 0x%x", rc);
    }
    Plugins_Exit();
    Log_Exit();
    pluginRuntimeExit();
    return rc;
}
