// overlay.h for code that is inside of a game
#include "nx2-imgui/mod.h"
#include "../../backends/imgui_impl_nvn.h"
#include "../common/clock.h"
#include "../common/control.h"
#include "../common/draw.h"
#include "../common/input.h"
#include "../common/timing.h"
#include "../common/ui.h"
#include "fonts.h"
#include "imgui.h"
#include "log.h"
#include "log_file.h"
#include "mouse.h"
#include "nx2-imgui/links.h"
#include "stack.h"
#include "touch.h"
#include <algorithm>
#include <string.h>
#include <utility>

static constexpr u64 DefaultMenuButtons = HidNpadButton_StickL | HidNpadButton_StickR;
static constexpr u16 DefaultPaperWhite = 203; // nits
// for Mod_NeedsPicture
static constexpr int PicturesPerChange = 3; // until the windows show all that a button did
static constexpr u64 HeldButtonMs = 100, NoControllerMs = 1000;

struct GameWindow
{
    const void*       Id; // nvn's window or builder
    NvnDevice*        Device;
    const NvnTexture* Textures[4];
};

static struct
{
    // the game can ask for these on any thread
    std::atomic<bool> IsHandheld, IsHdr;
    std::atomic<u16> PaperWhite = DefaultPaperWhite;
    GameWindow       Builder; // the last one
    GameWindow       Windows[8];
    int              NextWindow;
    NvnDevice*       Device; // of the backend
    const char*      DeviceError;

    MenuControl      Menu;
    InputState       Input;   // with all buttons that were down since the last picture
    DrawRequest      Request; // what the last picture shows
    Timing           Time;    // of the last picture
    TimingSecond     Second;
    u64              HudAt;   // when it's drawn again

    InputState       LastInput;        // of the game's last picture
    u64              LastDirection;    // of its left stick
    u64              ShownAt;
    int              PicturesLeft;     // that a button still needs
} g_Mod;

alignas(16) static char g_Stack[0x10000];

// why there are no windows, or null
static std::atomic<const char*> g_Error;

// it comes again with each picture, and would replace everything else in the log
static void SetError(const char* error)
{
    if (error != nullptr && error != g_Error)
        Overlay_Log("%s", error);
    g_Error = error;
}

const char* Mod_GetLog()
{
    const char* error = g_Error;
    return error != nullptr ? error : Log_GetLast();
}

static void DrawWindows()
{
    auto& g = g_Mod;
    const u64 start = NowNs();
    Fonts_Update();
    if (ImGui::GetCurrentContext() == nullptr)
        Ui_Init();
    Fonts_AddNew();
    Overlay_Draw(g.Request);
    const u64 ui_done = NowNs();
    SetError(ImGui_ImplNvn_RenderDrawData(ImGui::GetDrawData()));
    g.Time = { (ui_done - start) / 1e6f, (NowNs() - ui_done) / 1e6f, 0 };
}

// ---- the game's nvn

// what the game would call without us
static struct
{
    void  (*DeviceFinalize)(NvnDevice*);
    void* (*DeviceGetProcAddress)(const NvnDevice*, const char* name);
    void  (*WindowBuilderSetDevice)(NvnWindowBuilder*, NvnDevice*);
    void  (*WindowBuilderSetTextures)(NvnWindowBuilder*, int count, const NvnTexture* const* textures);
    u8    (*WindowInitialize)(NvnWindow*, const NvnWindowBuilder*);
    void  (*QueuePresentTexture)(NvnQueue*, NvnWindow*, int index);
} g_Nvn;

static void StopBackend()
{
    if (g_Mod.Device != nullptr)
        ImGui_ImplNvn_Shutdown();
    g_Mod.Device = nullptr;
}

static void OnDeviceFinalize(NvnDevice* device)
{
    if (device == g_Mod.Device)
        StopBackend();
    g_Nvn.DeviceFinalize(device);
}

static GameWindow& GetBuilder(const NvnWindowBuilder* builder)
{
    GameWindow& last = g_Mod.Builder;
    if (last.Id != builder)
        last = { builder };
    return last;
}

static void OnWindowBuilderSetDevice(NvnWindowBuilder* builder, NvnDevice* device)
{
    GetBuilder(builder).Device = device;
    g_Nvn.WindowBuilderSetDevice(builder, device);
}

static void OnWindowBuilderSetTextures(NvnWindowBuilder* builder, int count, const NvnTexture* const* textures)
{
    GameWindow& window = GetBuilder(builder);
    std::copy_n(textures, std::min(count, IM_COUNTOF(window.Textures)), window.Textures);
    g_Nvn.WindowBuilderSetTextures(builder, count, textures);
}

static GameWindow* FindWindow(const NvnWindow* window)
{
    for (GameWindow& known : g_Mod.Windows)
        if (known.Id == window)
            return &known;
    return nullptr;
}

static u8 OnWindowInitialize(NvnWindow* window, const NvnWindowBuilder* builder)
{
    auto& g = g_Mod;
    GameWindow* known = FindWindow(window);
    // games only have a few, so the oldest is long gone
    if (known == nullptr)
        known = &g.Windows[g.NextWindow++ % IM_COUNTOF(g.Windows)];
    *known = GetBuilder(builder);
    known->Id = window;
    return g_Nvn.WindowInitialize(window, builder);
}

// returns what went wrong, or null
static const char* FindPicture(const NvnWindow* window, int index)
{
    auto& g = g_Mod;
    const GameWindow* known = FindWindow(window);
    if (known == nullptr || known->Device == nullptr || known->Textures[index] == nullptr)
        return "the game set up nvn in a way that isn't known";
    // games can use another one after a video
    if (known->Device != g.Device)
    {
        StopBackend();
        g.Device = known->Device;
        Stack_Call([] { g_Mod.DeviceError = ImGui_ImplNvn_Init(g_Mod.Device, g_Nvn.DeviceGetProcAddress); }, g_Stack + sizeof(g_Stack));
    }
    return g.DeviceError != nullptr ? g.DeviceError : ImGui_ImplNvn_SetTarget(window, known->Textures[index], g.IsHdr ? g.PaperWhite.load() : 0);
}

static void CloseAfter(const char* error)
{
    SetError(error);
    g_Mod.Menu.Close(); // or the game would get no input
    g_Mod.Request = {};
}

// a touch counts as one too
static u64 GetButtons(const InputState& in, u64 direction) { return in.Buttons | direction | (u64)in.Touching << 63; }

// direction is the one of the left stick
static bool HasChanged(const InputState& in, u64 direction)
{
    const InputState& last = g_Mod.LastInput;
    return GetButtons(in, direction) != GetButtons(last, g_Mod.LastDirection) || in.Mouse != last.Mouse || in.MouseX != last.MouseX || in.MouseY != last.MouseY;
}

static bool HasMenuButtons(const InputState& in)
{
    const u64 buttons = g_Overlay.Info.MenuButtons != 0 ? g_Overlay.Info.MenuButtons : DefaultMenuButtons;
    return (in.Buttons & buttons) == buttons;
}

static void ShowWindows(NvnQueue* queue, const NvnWindow* window, int index)
{
    auto& g = g_Mod;
    auto& o = g_Overlay;
    if (o.Info.OnDrawMenu != nullptr)
    {
        InputState in = Input_Read();
        const u64 direction = Ui_GetDirection(in.StickL, g.LastDirection);
        g.PicturesLeft = HasChanged(in, direction) ? PicturesPerChange - 1 : std::max(g.PicturesLeft - 1, 0);
        g.LastInput = in;
        g.LastDirection = direction;
        g.ShownAt = NowMs();
        g.Menu.Update({ .Combo = !o.StopRequested && HasMenuButtons(in), .Any = in.Buttons != 0 || in.Touching });
        if (g.Menu.Open)
        {
            Touch_Start();
            Mouse_Start();
        }
        if (o.StopRequested)
            g.Menu.Close();
        Input_Block(g.Menu.BlockGame);
        in.Buttons |= g.Input.Buttons;
        g.Input = g.Menu.PassInput ? in : InputState{};
    }
    const bool menu = g.Menu.Open, hud = o.Info.OnDrawHud != nullptr && !o.HudOff && !o.StopRequested;
    if (o.IsMenuOpen && !menu)
        Stack_Call([] { Overlay_CheckClosed({}); }, g_Stack + sizeof(g_Stack));
    if (!menu && !hud)
    {
        g.Request = {};
        return;
    }
    if (const char* error = FindPicture(window, index))
        return CloseAfter(error);
    const u64 start = NowNs(), now = start / 1000000;
    const bool was_menu = g.Request.Menu, was_hud = g.Request.Hud, was_empty = !was_menu && !was_hud;
    if (was_empty)
        g.Second = { .Start = now };
    o.Status.Handheld = g.IsHandheld;
    o.Status.Width = (int)ImGui_ImplNvn_GetSize().x;
    o.Status.Height = (int)ImGui_ImplNvn_GetSize().y;
    g.Second.Update(o.Status, now);
    const bool draw = menu || menu != was_menu || hud != was_hud || now >= g.HudAt || ImGui_ImplNvn_IsOutdated();
    if (draw)
    {
        g.Request = { g.Input, o.Status, menu, hud, (menu && !was_menu) || (hud && was_empty) };
        Stack_Call(DrawWindows, g_Stack + sizeof(g_Stack));
        g.Input = {};
        g.HudAt = now + Overlay_GetHudIntervalMs();
        if (o.Leave.exchange(MenuLeave_None) != MenuLeave_None && menu)
        {
            g.Menu.Close();
            g.PicturesLeft = std::max(g.PicturesLeft, 1); // or it stays on screen in a paused game
        }
    }
    const u64 draw_done = NowNs();
    if ((g.DeviceError = ImGui_ImplNvn_Show(queue)) != nullptr)
        return CloseAfter(g.DeviceError);
    if (draw)
    {
        g.Time.Present = (NowNs() - draw_done) / 1e6f;
        g.Second.Sum.Add(g.Time);
    }
}

bool Mod_NeedsPicture()
{
    auto& g = g_Mod;
    // or nobody could open the menu to go on
    if (g_Error != nullptr)
        return true;
    const u64 passed = NowMs() - g.ShownAt;
    // only the game can look for another one
    if (!Input_Refresh() && passed >= NoControllerMs)
        return true;
    const InputState in = Input_Read();
    if (g.Menu.BlockGame || HasMenuButtons(in))
    {
        const u64 direction = Ui_GetDirection(in.StickL, g.LastDirection);
        if (HasChanged(in, direction) || (GetButtons(in, direction) != 0 && passed >= HeldButtonMs))
            return true;
    }
    return g.PicturesLeft > 0 || (g.Menu.Open && g_Overlay.Leave != MenuLeave_None);
}

static void OnQueuePresentTexture(NvnQueue* queue, NvnWindow* window, int index)
{
    ShowWindows(queue, window, index);
    g_Nvn.QueuePresentTexture(queue, window, index);
}

static void* OnDeviceGetProcAddress(const NvnDevice* device, const char* name);

// the game gets ours instead of these
static void* Replace(const char* name, void* function)
{
#define REPLACE(nvn_name, replacement) \
    if (function != nullptr && strcmp(name, "nvn" #nvn_name) == 0) \
    { \
        g_Nvn.nvn_name = (decltype(g_Nvn.nvn_name))function; \
        return (void*)replacement; \
    }
    REPLACE(DeviceGetProcAddress, OnDeviceGetProcAddress)
    REPLACE(DeviceFinalize, OnDeviceFinalize)
    REPLACE(WindowBuilderSetDevice, OnWindowBuilderSetDevice)
    REPLACE(WindowBuilderSetTextures, OnWindowBuilderSetTextures)
    REPLACE(WindowInitialize, OnWindowInitialize)
    REPLACE(QueuePresentTexture, OnQueuePresentTexture)
#undef REPLACE
    return function;
}

static void* OnDeviceGetProcAddress(const NvnDevice* device, const char* name) { return Replace(name, g_Nvn.DeviceGetProcAddress(device, name)); }

// ---- the game's links

enum { Link_NvnBootstrapLoader, Link_OperationMode, Link_HdrStatus, Link_HdrPaperWhite, Link_Count };
static Link g_Links[Link_Count];

template <typename F> static F* GetOriginal(int link, F*) { return (F*)g_Links[link].Original; }

static void* BootstrapLoader(const char* name) { return Replace(name, GetOriginal(Link_NvnBootstrapLoader, BootstrapLoader)(name)); }

static int GetOperationMode()
{
    const int mode = GetOriginal(Link_OperationMode, GetOperationMode)();
    g_Mod.IsHandheld = mode == 0;
    return mode;
}

static Result QueryDisplayHdrStatus(bool* on, u32* format, u16* max_nits, const void* display)
{
    const Result rc = GetOriginal(Link_HdrStatus, QueryDisplayHdrStatus)(on, format, max_nits, display);
    g_Mod.IsHdr = R_SUCCEEDED(rc) && *on;
    return rc;
}

static Result QueryDisplayHdrPaperWhite(u16* nits, const void* display)
{
    const Result rc = GetOriginal(Link_HdrPaperWhite, QueryDisplayHdrPaperWhite)(nits, display);
    if (R_SUCCEEDED(rc))
        g_Mod.PaperWhite = *nits;
    return rc;
}

static Result ReplaceLinks()
{
    g_Links[Link_NvnBootstrapLoader] = { "nvnBootstrapLoader", (void*)BootstrapLoader };
    g_Links[Link_OperationMode] = { "_ZN2nn2oe16GetOperationModeEv", (void*)GetOperationMode };
    g_Links[Link_HdrStatus] = { "_ZN2nn2vi21QueryDisplayHdrStatusEPbPNS0_15HdrOutputFormatEPtPKNS0_7DisplayE", (void*)QueryDisplayHdrStatus };
    g_Links[Link_HdrPaperWhite] = { "_ZN2nn2vi25QueryDisplayHdrPaperWhiteEPtPKNS0_7DisplayE", (void*)QueryDisplayHdrPaperWhite };
    Links_Replace(g_Links, Link_Count, true);
    if (g_Links[Link_NvnBootstrapLoader].Original != nullptr)
        return 0;
    SetError("the game has no link to nvn that can be changed");
    return MAKERESULT(Module_Libnx, LibnxError_NotFound);
}

Result Overlay_Run(const OverlayInfo& info)
{
    g_Overlay.Info = info;
    // now, as only the game's own threads can open it later
    if (info.Name != nullptr && Overlay_OpenSdCard())
        LogFile_Start();
    Result rc = ReplaceLinks();
    if (R_SUCCEEDED(rc) && info.OnDrawMenu != nullptr && R_FAILED(rc = Input_Init()))
        SetError("the game doesn't read controllers in a known way");
    return rc;
}
