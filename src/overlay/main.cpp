// shows the windows of all plugins on one layer

#include "../common/clock.h"
#include "../common/control.h"
#include "../common/input.h"
#include "../common/raster.h"
#include "../common/timing.h"
#include "../common/ui.h"
#include "../plugin/control.h"
#include "../plugin/log.h"
#include "../plugin/system_fonts.h"
#include "hud_gate.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "menu.h"
#include "menu_fade.h"
#include "notifications.h"
#include "plugins.h"
#include "screen.h"
#include "strips.h"
#include "system.h"
#include "updater.h"
#include <algorithm>
#include <kaihen/plugin.h>
#include <string.h>
#include <string>
#include <utility>

extern "C"
{
    u32 __nx_applet_type = AppletType_None;
    size_t __nx_heap_size = 0x2000000;
    void __appInit() {}
    void __appExit() {}
}

static constexpr size_t StackSize = 0x10000; // as in mods
static constexpr u64 MenuCombo = HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Minus;
static constexpr u64 ChatHoldMs = 275;    // and the 225 ms before in.Chat. a tap opens gamechat
static constexpr u64 FrameNs = 16666667;
static constexpr u64 IdleNs = 33333333;
static constexpr u64 MaxStepMs = 33;     // of a fade, so that nobody misses it if a picture takes long
static constexpr u64 BufferPollNs = 2000000;
static constexpr u64 MinWaitNs = 1000000;
static constexpr u64 GameCheckMs = 250;
static constexpr u64 GameGoneMs = 1000;   // a single check can fail while the game still runs
static constexpr u64 FocusCheckMs = 1000;
static constexpr u64 FocusDelayMs = 2000; // until the console knows about a press of home
static constexpr u64 ModeCheckMs = 1000;
static constexpr u64 DockSettleMs = 2000; // for the system to set up the new screen
static constexpr u64 RetryMs = 5000;
static constexpr u64 CaptureMs = 600;     // screenshots don't work while the layer is shown
static constexpr u64 BufferWaitMs = 100;
static constexpr u64 MenuWaitMs = 500;   // then it says that it waits for the plugin
static constexpr u64 IdleCheckMs = 1000; // for changes in plugins that aren't on screen. others are asked as often, or they'd notice too late that they should stop
static constexpr int MaxFailedPresents = 5;

// what fades on its own
enum : u8
{
    Layer_None,
    Layer_Left, // the last menu
    Layer_Menu,
    Layer_Notifications, // one for each
};

enum View
{
    View_None,
    View_Hud,
    View_Menu,
};

// what is running below the overlay
struct GameWatch
{
    RunningPrograms Programs;
    SystemFocus     Focus;
    u64             SeenAt, CheckAt, FocusCheckAt;
    u64             HomeAt;   // when it was pressed
    bool            WasHome;
    bool            LeftGame; // with home, and the console doesn't know yet

    void UpdateHome(bool home, u64 now)
    {
        if (home && !WasHome)
        {
            HomeAt = now;
            Focus = System_FindFocus();
            // a second press goes back to the game
            LeftGame = Focus.Game && !LeftGame;
        }
        else if (LeftGame && (!Focus.Game || now - HomeAt >= FocusDelayMs || (home && now - HomeAt >= HudGate::HoldMs)))
        {
            // it knows now, or quick settings opened above the game
            LeftGame = false;
            FocusCheckAt = now;
        }
        WasHome = home;
    }
    void Update(u64 now, bool is_first)
    {
        if (now >= CheckAt)
        {
            CheckAt = now + GameCheckMs;
            RunningPrograms found = System_FindPrograms();
            // nobody saw the game a moment ago, so one failed check would be enough to miss it
            if (is_first && found.Game == 0)
                found = System_FindPrograms();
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
    // the home menu only opens once the button is released, or quick settings if it's held
    bool IsPlaying() const { return Programs.Game != 0 && Focus.Game && (!LeftGame || WasHome); }
    u64 InFrontPid() const { return IsPlaying() ? Programs.Game : Programs.Home; }
};

// what arrived since it was last logged, also while the layer is closed. it tells if input is missing or only ignored
struct InputCount
{
    int  Touches, Sticks, Buttons;
    u64  LastButtons;
    bool WasTouching;

    void Add(const InputState& in)
    {
        const u64 pressed = in.Buttons & ~LastButtons;
        Touches += in.Touching && !WasTouching;
        Sticks += (in.Buttons & StickDirections) != 0 && (LastButtons & StickDirections) == 0;
        Buttons += __builtin_popcountll(pressed & ~StickDirections);
        LastButtons = in.Buttons;
        WasTouching = in.Touching;
    }
    void Log(const char* when)
    {
        Overlay_Log("input %s: %d touches, %d stick moves, %d buttons, held 0x%lx%s", when, Touches, Sticks, Buttons, LastButtons, WasTouching ? " and a touch" : "");
        Touches = Sticks = Buttons = 0;
    }
};

// what is in the place of the menu. it fades to the next one if this changes
struct MenuContent
{
    bool          IsOpen;
    const Plugin* From;    // null for the list and its pages
    bool          IsOwn;   // one of those, or the message that it waits for the plugin
    int           Page;
    bool          IsLight;
    bool operator==(const MenuContent&) const = default;
};

struct Host
{
    OverlayStatus Status;
    MenuSettings  Settings;
    bool          SystemLight; // the console's theme, even if the menu has its own
    GameWatch     Game;
    MenuControl   Menu;
    InputCount    Input;
    u64           ChatHeldAt; // if it stays down
    bool          OpenedWithChat;
    Plugin*       MenuPlugin; // the one whose menu is open, null for the list
    bool          IsFromList; // it was chosen there
    u64           MenuAt;     // when it was chosen
    RasterScene   Own;        // the list, or that it waits for the plugin. and notifications
    bool          IsOwnShown; // the list or that message
    int           OwnMenuCount; // how much of it is the menu, the rest are the notifications
    bool          HasNotifications; // on screen
    HudGate       Hud;
    bool          WasWatching; // what runs below. nothing needed to know it otherwise
    u32           Sleeps;      // the last known ones
    bool          HasSlept;    // so the menu closes
    View          Shown;
    MenuContent   Content;     // the last one, also if it isn't there yet
    bool          HasContent;  // it was on screen
    FadeTime      ContentFade;
    LeftMenu      Left;        // the one before that, while it fades out
    bool          OnlyFades;   // the layer is only open for that
    u64           SteppedAt;
    bool          GameBlocked;
    u64           BlockAt;

    Result        HelperResult; // if it failed, only one thread draws

    // since the layer was opened
    RasterContent Buffers[ScreenBufferCount];
    RasterContent OnScreen;
    bool          HasPicture, NeedsDraw;
    int           FailedPresents;
    u64           AskedAtNs, BufferWaitSince, CaptureUntil, ModeCheckAt;
    TimingSum     Session;
    TimingSecond  Second;

    u64           OpenAfter;
    Result        OpenError;
};

static Host g_Host;

static bool IsHudOn(const Plugin& plugin) { return plugin.IsConnected() && plugin.Info.HasHud && plugin.HudShown; }

// something can be on top of what is in front now
static bool CanShow(const Host& h, bool outside_games) { return h.Game.IsPlaying() || (outside_games && h.Game.Focus.Unlocked); }
static bool FitsHud(const Host& h, const Plugin& plugin) { return IsHudOn(plugin) && CanShow(h, plugin.Info.HudOutsideGames); }
// even if it doesn't fit now
static bool HasHud() { return !Notifications_IsEmpty() || std::any_of(g_Plugins, g_Plugins + MaxPlugins, IsHudOn); }

// only if they are other ones than the last time, the layer opens and closes a lot
static void LogHuds()
{
    static std::string logged;
    std::string names;
    for (const Plugin& plugin : g_Plugins)
        if (plugin.Wanted.Hud)
            names += (names.empty() ? "" : ", ") + std::string(plugin.Info.Name);
    if (names.empty() || names == logged)
        return;
    logged = names;
    Overlay_Log("hud: %s", names.c_str());
}

// tells each plugin's slot what should be on screen
static void SetWanted(Host& h)
{
    bool changed = false;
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
        changed |= wanted.Hud != plugin.Wanted.Hud;
        plugin.Wanted = wanted;
        plugin.DrawAt = 0;
    }
    if (changed)
        LogHuds();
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
    memset(h.Buffers, 0, sizeof(h.Buffers));
    memset(&h.OnScreen, 0, sizeof(h.OnScreen));
    h.HasPicture = false;
    h.NeedsDraw = true;
    h.FailedPresents = 0;
    h.BufferWaitSince = h.CaptureUntil = 0;
    h.ModeCheckAt = NowMs() + ModeCheckMs;
    h.Session = {};
    h.Second = { .Start = NowMs() };
    Overlay_Log("open: %s, game %lu%s, took %.1f ms", status.Handheld ? "handheld" : "docked", status.GamePid,
        status.GamePid != 0 && !h.Game.IsPlaying() ? " behind the home menu" : "", (NowNs() - start) / 1e6);
    h.Input.Log("before");
    return 0;
}

// when there is no time for it, or nothing to see
static void EndFades(Host& h)
{
    h.Left.Clear();
    h.Content = {};
    h.HasContent = false;
}

static void Close(Host& h, const char* reason)
{
    const u64 start = NowNs();
    Screen_Close(h.Game.InFrontPid(), h.Game.Programs.Home);
    const float took = (NowNs() - start) / 1e6f;
    h.BufferWaitSince = 0;
    h.Shown = View_None;
    h.HasNotifications = h.OnlyFades = false;
    EndFades(h);
    SetWanted(h);

    const Timing average = h.Session.Average(), max = h.Session.Max;
    Overlay_Log("close: %s, took %.1f ms. %d pictures, average/max ms: ui %.2f/%.2f, draw %.2f/%.2f, present %.2f/%.2f, second thread 0x%x", reason, took, h.Session.Count,
        average.Ui, max.Ui, average.Draw, max.Draw, average.Present, max.Present, h.HelperResult);
    h.Input.Log("while it was open");
}

// its picture can also have a hud, which stays as it is. older plugins don't tell what is from the menu, then nothing fades
static bool IsFromMenu(const Plugin& plugin, const RasterBatch& batch) { return !plugin.Wanted.Hud || batch.Layer == PictureLayer_Menu; }

// a plugin can send another one, or be gone
static bool HasTexture(const RasterTexture& texture)
{
    if (std::any_of(g_Plugins, g_Plugins + MaxPlugins, [&](const Plugin& plugin) { return plugin.Picture.HasTexture(texture); }))
        return true;
    if (ImGui::GetCurrentContext() == nullptr)
        return false;
    const auto& own = ImGui::GetPlatformIO().Textures;
    return std::any_of(own.begin(), own.end(), [&](const ImTextureData* tex) { return tex->Pixels != nullptr && tex->Pixels == texture.Pixels && tex->TexID == texture.Id; });
}

static bool HasPluginMenu(const Host& h) { return h.MenuPlugin != nullptr && h.MenuPlugin->Wanted.Menu && h.MenuPlugin->IsShown(); }

// from back to front
static RasterScene GetScene(const Host& h)
{
    static ImVector<RasterBatch> batches;
    batches.resize(0);
    const auto add_batch = [&](RasterBatch batch, u8 layer, float opacity)
    {
        batch.Layer = layer;
        batch.Opacity = (u8)(opacity * 255 + 0.5f);
        if (batch.Opacity != 0)
            batches.push_back(batch);
    };
    const auto add = [&](const RasterScene& scene)
    {
        for (int i = 0; i < scene.Count; i++)
            add_batch(scene.Batches[i], Layer_None, 1);
    };
    const float opacity = h.ContentFade.GetIn();
    for (const Plugin& plugin : g_Plugins)
        if (plugin.IsShown() && !plugin.Wanted.Menu)
            add(plugin.Picture.GetScene());
    for (const RasterBatch& batch : h.Left.Batches)
        if (HasTexture(batch.Tex))
            add_batch(batch, Layer_Left, h.Left.GetOpacity());
    if (HasPluginMenu(h))
    {
        const RasterScene scene = h.MenuPlugin->Picture.GetScene();
        for (int i = 0; i < scene.Count; i++)
            add_batch(scene.Batches[i], Layer_Menu, IsFromMenu(*h.MenuPlugin, scene.Batches[i]) ? opacity : 1);
    }
    if (h.IsOwnShown || h.HasNotifications)
        for (int i = 0; i < h.Own.Count; i++)
        {
            const RasterBatch& batch = h.Own.Batches[i];
            const bool is_menu = i < h.OwnMenuCount;
            add_batch(batch, is_menu ? Layer_Menu : batch.Layer, is_menu ? opacity : batch.Opacity / 255.0f);
        }
    return { batches.Data, batches.Size };
}

// call it before anything of the last picture changes. keeps what was in the place of the menu if that is something else now
static void FollowMenu(Host& h)
{
    MenuContent next = {};
    if (h.Shown == View_Menu)
        next = { true, h.MenuPlugin, h.IsOwnShown, h.IsOwnShown && h.MenuPlugin == nullptr ? Menu_GetPage() : 0, h.Status.LightTheme };
    const MenuContent last = h.Content;
    if (next == last)
        return;
    h.Content = next;
    const bool was_shown = std::exchange(h.HasContent, false);
    const float opacity = h.ContentFade.GetIn();
    h.ContentFade = {};
    if (!was_shown)
        return;
    std::vector<RasterBatch> batches;
    if (last.IsOwn)
        batches.assign(h.Own.Batches, h.Own.Batches + h.OwnMenuCount);
    else if (last.From->Wanted.Menu && last.From->IsShown())
    {
        const RasterScene scene = last.From->Picture.GetScene();
        std::copy_if(scene.Batches, scene.Batches + scene.Count, std::back_inserter(batches), [&](const RasterBatch& batch) { return IsFromMenu(*last.From, batch); });
    }
    // without the last one, the next one would only flash
    if (!h.Left.Take(batches.data(), batches.size(), opacity))
        h.ContentFade.Progress = 1;
}

static bool IsFading(const Host& h) { return !h.Left.IsEmpty() || (h.HasContent && !h.ContentFade.IsDone()); }

static void StepFades(Host& h, u64 now)
{
    const float ms = std::min(now - std::exchange(h.SteppedAt, now), MaxStepMs);
    if (!IsFading(h))
        return;
    h.NeedsDraw = true;
    if (h.HasContent)
        h.ContentFade.Step(ms);
    h.Left.Time.Step(ms);
    if (h.Left.Time.IsDone())
        h.Left.Clear();
}

// it only starts once there is something to see
static void StartFade(Host& h)
{
    if (h.HasContent || !h.Content.IsOpen || !(h.Content.IsOwn || HasPluginMenu(h)))
        return;
    h.HasContent = h.NeedsDraw = true;
    h.ContentFade.Step(FrameNs / 1e6f);
}

// false if it has to be tried again soon
static bool Draw(Host& h)
{
    StartFade(h);
    h.NeedsDraw |= Plugins_TakeChanges();
    const u64 start = NowNs(), now = start / 1000000;
    // the display only takes one more picture while the layer is hidden
    if (now < h.CaptureUntil)
        h.BufferWaitSince = 0;
    if (!h.NeedsDraw || now < h.CaptureUntil)
        return true;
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

    static constexpr RasterTarget target = { ScreenWidth, ScreenHeight };
    const RasterScene scene = GetScene(h);
    static RasterContent content; // too large for the stack
    Raster_GetContent(target, scene, &content);
    if (h.HasPicture && content == h.OnScreen)
        return true;
    // the buffer can be more than one picture behind
    Strips_Draw(target, scene, Raster_FindChanges(target, h.Buffers[buffer.Index], content), buffer.Strips);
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
    h.Second.Sum.Add(timing);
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
    // a hud can be on without anything to show. then the console shows its own ui by itself, which is safer. but only once
    // the display is done with the picture before that, or it stays on screen
    static constexpr RasterContent nothing = {};
    ScreenBuffer next;
    if (!h.HasPicture || now < h.CaptureUntil || (h.OnScreen == nothing && Screen_GetBuffer(&next)))
    {
        Screen_Hide();
        return nullptr;
    }
    if (const Result rc = Screen_Show(h.Game.InFrontPid(), h.Game.Programs.Home); R_FAILED(rc))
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

static void OpenList(Host& h)
{
    h.MenuPlugin = nullptr;
    h.IsFromList = false;
    if (ImGui::GetCurrentContext() != nullptr)
        Ui_Reopen();
    Menu_Open();
    // it shows what they do now, and not a second ago
    for (Plugin& plugin : g_Plugins)
        plugin.DrawAt = 0;
}

static void LeaveMenu(Host& h, MenuLeave leave)
{
    if (leave == MenuLeave_Back && h.IsFromList)
    {
        OpenList(h);
        h.Menu.HoldInput();
        return;
    }
    h.MenuPlugin = nullptr;
    h.Menu.Close();
}

static View FindView(Host& h, const InputState& in, u64 now)
{
    if (!in.Chat)
        h.ChatHeldAt = now + ChatHoldMs;
    const bool combo = (in.Buttons & MenuCombo) == MenuCombo, was_open = h.Menu.Open;
    h.Menu.Update({ combo || now >= h.ChatHeldAt, Input_IsHeld(in), in.Home || in.Power });
    if (h.Menu.Open && !was_open)
        h.OpenedWithChat = !combo;
    if (h.MenuPlugin != nullptr)
    {
        // it was stopped, or asked for that
        const MenuLeave leave = h.MenuPlugin->IsConnected() ? std::exchange(h.MenuPlugin->Leave, MenuLeave_None) : MenuLeave_Close;
        if (leave != MenuLeave_None)
            LeaveMenu(h, leave);
    }
    h.Game.UpdateHome(in.Home, now);
    const bool was_watching = std::exchange(h.WasWatching, HasHud() || h.Menu.Open || h.Shown != View_None);
    if (h.WasWatching)
    {
        const u64 last_game = h.Game.Programs.Game;
        h.Game.Update(now, !was_watching);
        // a new game needs a moment until it has something to show. it can run for long already if nobody has looked before
        if (h.Game.Programs.Game != last_game)
            h.Hud.Hide(was_watching ? now : Control_GetLastGameChange());
    }
    h.Hud.Update(now, in.Home || in.Power);
    // the power button closes the menu, but the console can also go to sleep by itself. without the menu, nobody may have looked for long
    h.HasSlept = std::exchange(h.Sleeps, h.Game.Focus.Sleeps) != h.Game.Focus.Sleeps && was_open;
    if (h.HasSlept)
        h.Menu.Close();
    if (h.Menu.Open)
    {
        h.OnlyFades = false;
        return View_Menu;
    }
    // the console's own menus open right away, so it can't still be there then
    if (h.HasSlept || in.Home || in.Power)
        EndFades(h);
    const bool has_hud = (!Notifications_IsEmpty() && CanShow(h, true)) || std::any_of(g_Plugins, g_Plugins + MaxPlugins, [&](const Plugin& plugin) { return FitsHud(h, plugin); });
    if (has_hud && h.Hud.Visible)
    {
        h.OnlyFades = false;
        return View_Hud;
    }
    if (!(h.Shown == View_Menu && h.HasContent) && h.Left.IsEmpty())
        return View_None;
    h.OnlyFades = true;
    return View_Hud;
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

// if there is only one, it opens without the list. but only the list says that a plugin was refused
static Plugin* FindOnlyMenu()
{
    if (std::any_of(g_RefusedPlugins, g_RefusedPlugins + MaxPlugins, [](const RefusedPlugin& plugin) { return plugin.IsRunning(); }))
        return nullptr;
    Plugin* found = nullptr;
    for (Plugin& plugin : g_Plugins)
        if (plugin.HasMenu())
        {
            if (found != nullptr)
                return nullptr;
            found = &plugin;
        }
    return found;
}

// what opens first, or null for the list. the combo always opens that, or there'd be no way to the settings, updates and logs
static Plugin* FindFirstMenu(const Host& h)
{
    if (!h.OpenedWithChat)
        return nullptr;
    const char* name = h.Settings.HoldPlugin;
    if (!*name)
        return FindOnlyMenu();
    for (Plugin& plugin : g_Plugins)
        if (plugin.HasMenu() && strcmp(plugin.Info.Name, name) == 0)
            return &plugin;
    Overlay_Log("holding c opens the list, %s isn't connected", name);
    return nullptr;
}

static void ApplyTheme(Host& h)
{
    if (h.Settings.Theme == MenuTheme_System)
    {
        if (const Result rc = System_IsLight(&h.SystemLight); R_FAILED(rc))
            Overlay_Log("can't read the console's theme: 0x%x", rc);
    }
    h.Status.LightTheme = h.Settings.IsLight(h.SystemLight);
}

// opens or closes the layer
static void UpdateView(Host& h, View view, u64 now)
{
    const char* close_reason = nullptr;
    if (h.Shown != View_None)
        close_reason = view == View_None ? (h.Shown != View_Menu && !h.OnlyFades ? "hidden" : h.HasSlept ? "sleep mode" : "buttons") : CheckSystem(h, now);
    else if (view != View_None && !TryOpen(h, view, now))
    {
        h.Menu.Close();
        return;
    }
    if (close_reason != nullptr)
    {
        // if there's just nothing left to show, the next hud or notification doesn't have to wait
        if (view == View_None && !HasHud())
            Close(h, close_reason);
        else
            CloseAll(h, close_reason, now);
        return;
    }
    if (view == View_Menu && h.Shown != View_Menu)
    {
        h.Settings.Load();
        ApplyTheme(h);
        OpenList(h);
        h.MenuPlugin = FindFirstMenu(h);
        h.MenuAt = now;
        Updater_Open(h.Settings.ChecksDaily);
    }
    h.NeedsDraw |= view != h.Shown;
    h.Shown = view;
}

// what was just drawn here
static void TakeOwn(Host& h)
{
    static std::vector<RasterBatch> batches;
    const RasterScene scene = Raster_GetScene(ImGui::GetDrawData());
    batches.assign(scene.Batches, scene.Batches + scene.Count);
    // the notifications are in front of all windows
    const ImVector<ImDrawIdx>& front = ImGui::GetForegroundDrawList()->IdxBuffer;
    const auto is_in_front = [&](const RasterBatch& batch) { return batch.Idx >= front.begin() && batch.Idx < front.end(); };
    const auto first = std::find_if(batches.begin(), batches.end(), is_in_front);
    const NotificationCards cards = h.HasNotifications ? Notifications_GetCards() : NotificationCards{};
    for (auto batch = first; batch != batches.end(); ++batch)
    {
        const unsigned int idx = batch->Idx - front.begin();
        const NotificationCard* const card = std::find_if(cards.Cards, cards.Cards + cards.Count, [&](const NotificationCard& c) { return idx < c.IdxEnd; });
        if (idx < cards.IdxStart || card == cards.Cards + cards.Count)
            continue;
        batch->Layer = Layer_Notifications + (card - cards.Cards);
        batch->Opacity = (u8)(card->Opacity * 255 + 0.5f);
    }
    h.Own = { batches.data(), (int)batches.size() };
    h.OwnMenuCount = first - batches.begin();
    h.NeedsDraw = true;
}

static void DrawOwn(Host& h, const InputState& in, u64 now)
{
    if (ImGui::GetCurrentContext() == nullptr)
        Ui_Init();
    SystemFonts_Add();
    bool goes_back = false;
    Ui_Draw(in, h.Status, [&]
    {
        if (h.HasNotifications)
            Notifications_Draw();
        if (!h.IsOwnShown)
            return;
        const MenuTheme theme = h.Settings.Theme;
        Plugin* const chosen = Menu_Draw(h.MenuPlugin, h.Settings, &goes_back);
        if (theme != h.Settings.Theme)
            ApplyTheme(h);
        if (chosen == h.MenuPlugin)
            return;
        h.MenuPlugin = chosen;
        h.MenuAt = now;
        h.IsFromList = true;
        h.Menu.HoldInput();
    });
    TakeOwn(h);
    if (goes_back)
        LeaveMenu(h, MenuLeave_Back);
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
    const bool was_own_shown = h.IsOwnShown, had_notifications = h.HasNotifications;
    const bool has_new_notifications = h.Shown != View_None && Notifications_Update(now, had_notifications);
    h.HasNotifications = h.Shown != View_None && !Notifications_IsEmpty();
    h.IsOwnShown = h.Shown == View_Menu && (h.MenuPlugin == nullptr || (!h.MenuPlugin->IsShown() && now - h.MenuAt >= MenuWaitMs));
    h.NeedsDraw |= h.IsOwnShown != was_own_shown || h.HasNotifications != had_notifications;
    FollowMenu(h);
    // or buttons would press something in a menu that nobody sees
    const bool has_problem = h.MenuPlugin != nullptr && h.MenuPlugin->Problem != LinkProblem_None;
    if (has_problem)
        h.Menu.HoldInput();
    // the message about that still needs b. without a menu, notifications stay as they are until there are other ones
    if (h.IsOwnShown)
        DrawOwn(h, h.Menu.PassInput || has_problem ? in : InputState{}, now);
    else if (h.HasNotifications && (has_new_notifications || was_own_shown || !had_notifications))
        DrawOwn(h, {}, now);
    SetWanted(h);
    for (Plugin& plugin : g_Plugins)
    {
        if (plugin.Wanted.Menu)
            AddInput(plugin, h.Menu.PassInput ? in : InputState{});
        if (plugin.State != PluginState_Waiting || (!plugin.Wanted.Menu && now < plugin.DrawAt))
            continue;
        plugin.DrawAt = now + (plugin.Wanted.IsEmpty() ? IdleCheckMs : std::min<u64>(plugin.Info.HudIntervalMs, IdleCheckMs));
        DrawRequest request = {};
        request.Input = plugin.Wanted.Menu ? TakeInput(plugin) : InputState{};
        request.Status = h.Status;
        request.Menu = plugin.Wanted.Menu;
        request.Hud = plugin.Wanted.Hud;
        request.Opened = plugin.Opened;
        request.Describe = h.Shown == View_Menu && h.MenuPlugin == nullptr;
        request.MissingImage = plugin.Wanted.IsEmpty() ? 0 : plugin.Picture.FindMemoryForImage();
        plugin.Opened = false;
        Plugins_Ask(plugin, request);
    }
}

static void UpdateBlocking(Host& h, bool has_menu, u64 now)
{
    const bool block = has_menu || (h.GameBlocked && h.Menu.BlockGame);
    if (block != h.GameBlocked || (has_menu && now >= h.BlockAt))
    {
        Input_Block(block);
        h.BlockAt = now + GameCheckMs;
    }
    h.GameBlocked = block;
}

// once the menu's first picture is there, the list or the message that it waits for it has to go in the same picture
static void ReplaceOwnMenu(Host& h)
{
    if (!h.IsOwnShown || h.MenuPlugin == nullptr || !h.MenuPlugin->Wanted.Menu || !h.MenuPlugin->IsShown())
        return;
    h.IsOwnShown = false;
    FollowMenu(h);
    if (h.HasNotifications)
        DrawOwn(h, {}, NowMs());
}

static void WaitAndDraw(Host& h, u64 deadline)
{
    bool drawn = h.Shown == View_None;
    do
    {
        // a plugin that takes longer keeps its last picture
        if (!drawn && !Plugins_AreDrawing())
        {
            ReplaceOwnMenu(h);
            drawn = Draw(h);
        }
        const u64 now = NowNs();
        const u64 left = now + MinWaitNs < deadline ? deadline - now : MinWaitNs;
        Plugins_Wait(h.BufferWaitSince != 0 ? ImMin(left, BufferPollNs) : left);
    } while (NowNs() < deadline);
    if (!drawn)
    {
        ReplaceOwnMenu(h);
        Draw(h);
    }
}

static void RunLoop(Host& h)
{
    while (!Control_IsExitRequested())
    {
        const u64 start = NowNs(), now = start / 1000000;
        const InputState in = Input_Read();
        h.Input.Add(in);
        const View view = FindView(h, in, now);
        // the home menu needs the input right away, and closing the layer takes a while
        if (view != View_Menu)
            UpdateBlocking(h, false, now);
        UpdateView(h, view, now);
        UpdateBlocking(h, h.Shown == View_Menu, now);
        if (h.Shown != View_None)
        {
            if (in.Capture)
                h.CaptureUntil = now + CaptureMs;
            if (const char* reason = ShowLayer(h, now))
                CloseAll(h, reason, now);
        }
        if (h.Shown != View_None)
            h.Second.Update(h.Status, now);
        StepFades(h, now);
        AskPlugins(h, in, now);
        if (h.Shown != View_None)
            Screen_Ask120Hz(std::any_of(g_Plugins, g_Plugins + MaxPlugins, [](const Plugin& plugin) { return plugin.Wanted.Hud && plugin.Asks120Hz; }));
        const bool is_moving = h.Shown == View_Menu || IsFading(h) || (h.HasNotifications && Notifications_AreMoving());
        WaitAndDraw(h, start + (is_moving ? FrameNs : IdleNs));
    }
    if (h.Shown != View_None)
        Close(h, "stopped");
    if (h.GameBlocked)
        Input_Block(false);
    Updater_Exit();
}

static int Run(void*)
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
    const char* failed = "get memory for the screen";
    rc = Screen_Init();
    if (R_SUCCEEDED(rc))
    {
        failed = "read input";
        rc = Input_Init();
    }
    if (R_SUCCEEDED(rc))
    {
        g_Host.HelperResult = Strips_Init();
        // it only knows that the console was unlocked if it has looked before that. later, nobody may ask until there's a notification
        (void)System_FindFocus();
        RunLoop(g_Host);
        Input_Exit();
        Overlay_Log("stopped");
    }
    else
    {
        while (NowNs() < log_after && !Control_IsExitRequested())
            Plugins_Wait(IdleNs);
        if (NowNs() >= log_after)
            Overlay_Log("can't %s: 0x%x", failed, rc);
    }
    Plugins_Exit();
    Log_Exit();
    pluginRuntimeExit();
    return rc;
}

// kaihen starts plugins with a stack of 8 KB, which isn't enough for imgui
int main() { return pluginRunWithStack(Run, nullptr, StackSize); }
