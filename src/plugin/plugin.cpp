#include "nx2-imgui/overlay.h"
#include "../common/clock.h"
#include "../common/draw.h"
#include "../common/link.h"
#include "../common/picture.h"
#include "../common/ui.h"
#include "control.h"
#include "heap.h"
#include "image.h"
#include "imgui.h"
#include "log.h"
#include "ready.h"
#include "refresh_rate.h"
#include "system_fonts.h"
#include <algorithm>
#include <kaihen.h>
#include <kaihen/plugin.h>
#include <malloc.h>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <utility>

extern "C"
{
    u32 __nx_applet_type = AppletType_None;
    // the most that the heap can have. a plugin can define its own, a multiple of 2 MB
    __attribute__((weak)) size_t __nx_heap_size = 0x600000;
    void __appInit() {}
    void __appExit() {}
}

__attribute__((weak)) void Plugin_OnReady() {}

static constexpr u64 ConnectIntervalNs = 3000000000, StopCheckNs = 100000000;
static constexpr size_t StackSize = 0x10000; // as in mods

struct PictureMemory
{
    void*          Data;
    TransferMemory Handle;
};

static PictureMemory g_Shared;
static Service      g_Link;
static u64          g_SafeAt; // the console has started by then
static bool         g_WasStarted;
static bool         g_Asks120Hz;

void Plugin_Ask120Hz(bool ask) { g_Asks120Hz = ask; }

static Result OpenLink(Service* out)
{
    Service hen;
    Result rc = Link_OpenHen(&hen);
    if (R_FAILED(rc))
        return rc;
    HenPluginName name = {};
    memcpy(name.name, LinkPluginName, sizeof(LinkPluginName));
    rc = henOpenPlugin(&hen, &name, out);
    serviceClose(&hen);
    return rc;
}

static Result Share(PictureMemory* out, size_t size)
{
    void* data = memalign(0x1000, size);
    if (data == nullptr)
        return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    const Result rc = tmemCreateFromMemory(&out->Handle, data, size, Perm_Rw);
    if (R_FAILED(rc))
        free(data);
    else
        out->Data = data;
    return rc;
}

static void Unshare(PictureMemory* memory)
{
    tmemClose(&memory->Handle);
    free(memory->Data);
}

// for a picture of this size
static Result ShareMore(size_t picture_size)
{
    size_t size = g_Shared.Handle.size;
    while (size < picture_size)
        size *= 2;
    // both at once, because the console doesn't share a part twice, and the overlay still has the last one
    PictureMemory larger;
    Result rc = Share(&larger, size);
    if (R_FAILED(rc))
        return rc;
    const LinkMemory in = { (u32)size };
    rc = serviceDispatchIn(&g_Link, LinkCommand_SetMemory, in, .in_num_handles = 1, .in_handles = { larger.Handle.handle });
    if (R_SUCCEEDED(rc))
        std::swap(larger, g_Shared);
    Unshare(&larger);
    return rc;
}

// doesn't cut a letter in half
template<size_t Size> static void CopyText(char (&out)[Size], const char* text)
{
    if (!text)
        return;
    size_t end = strnlen(text, Size - 1);
    while (end && (text[end] & 0xC0) == 0x80)
        --end;
    memcpy(out, text, end);
    out[end] = 0;
}

static Result Connect()
{
    const OverlayInfo& info = g_Overlay.Info;
    Result rc = OpenLink(&g_Link);
    if (R_FAILED(rc))
        return rc;
    rc = Share(&g_Shared, LinkFirstMemorySize);
    if (R_SUCCEEDED(rc))
    {
        LinkConnect in = {};
        in.Version = LinkVersion;
        in.HudIntervalMs = Overlay_GetHudIntervalMs();
        in.HasMenu = info.OnDrawMenu != nullptr;
        in.HasHud = info.OnDrawHud != nullptr;
        in.HudOutsideGames = info.HudOutsideGames;
        CopyText(in.Name, info.Name);
        CopyText(in.Title, info.Title);
        CopyText(in.PluginVersion, info.Version);
        CopyText(in.Author, info.Author);
        CopyText(in.Repository, info.Repository);
        rc = serviceDispatchIn(&g_Link, LinkCommand_Connect, in, .in_num_handles = 1, .in_handles = { g_Shared.Handle.handle });
        if (R_FAILED(rc))
            Unshare(&g_Shared);
    }
    if (R_FAILED(rc))
        serviceClose(&g_Link);
    return rc;
}

static void Disconnect()
{
    serviceClose(&g_Link);
    Unshare(&g_Shared);
}

// imgui can't go on without memory, so better don't open the menu or the hud
static bool CanOpen()
{
    static bool was_logged;
    const bool has_room = Heap_HasRoom(ImGuiOpenSize);
    if (!has_room && !was_logged)
        Overlay_Log("can't open, there isn't enough memory. stop another plugin");
    was_logged = !has_room;
    return has_room;
}

static bool g_HudHasMoreImages; // the last picture was only of the hud, and not all of its images were sent

static LinkDone Draw(DrawRequest request)
{
    static bool is_hud_refused, is_menu_refused; // a hud goes on if only the menu can't open
    static bool was_too_large;
    static Result last_error;
    g_Overlay.Status = request.Status;
    Overlay_CheckClosed(request);
    // sends the same picture with more of the images. OnDrawHud keeps its interval, and can make new images each time
    const bool goes_on = std::exchange(g_HudHasMoreImages, false) && request.Hud && !request.Menu && !request.Opened && request.MissingImage == 0;
    if (!goes_on)
        Images_FreeDestroyed(); // the picture can still have them
    if (request.MissingImage != 0)
        Picture_SendAgain(request.MissingImage);
    size_t size = 0;
    bool has_more = false;
    if (request.Menu || request.Hud)
    {
        bool& is_refused = request.Menu ? is_menu_refused : is_hud_refused;
        request.Opened |= is_refused;
        is_refused = request.Opened && !CanOpen();
        if (is_refused)
            return { 0, !g_Overlay.HudOff, LinkProblem_NoMemory };
        if (request.Opened)
            SystemFonts_Add();
        if (!goes_on)
            Overlay_Draw(request);
        const size_t windows = Picture_GetSize(0);
        const bool too_large = windows > LinkMaxMemorySize;
        if (too_large && !was_too_large)
            Overlay_Log("can't show the windows, there is too much in them");
        was_too_large = too_large;
        if (too_large)
            return { 0, !g_Overlay.HudOff, LinkProblem_TooLarge };
        const size_t needed = Picture_GetSize(std::min(windows + PictureImageSpace, LinkMaxMemorySize));
        Result rc = needed > g_Shared.Handle.size ? ShareMore(needed) : 0;
        if (R_FAILED(rc) && windows > g_Shared.Handle.size)
            rc = ShareMore(windows);
        if (R_FAILED(rc) && rc != last_error)
            Overlay_Log("can't share enough memory for the windows: 0x%x", rc);
        last_error = rc;
        // it can still be enough if only images needed more
        size = Picture_Write(g_Shared.Data, g_Shared.Handle.size, &has_more);
        if (size == 0)
            return { 0, !g_Overlay.HudOff, LinkProblem_NoMemory };
        g_HudHasMoreImages = has_more && !request.Menu;
    }
    else
        size = Picture_WriteDestroyed(g_Shared.Data);
    LinkDone done = { (u32)size, !g_Overlay.HudOff };
    done.HasMoreImages = has_more;
    return done;
}

// is_needed if one of the other functions is called next
static void CallOnStart(bool is_needed)
{
    if (g_WasStarted || (!is_needed && NowNs() < g_SafeAt))
        return;
    g_WasStarted = true;
    if (g_Overlay.Info.OnStart != nullptr)
        g_Overlay.Info.OnStart();
}

static bool IsStopping() { return g_Overlay.StopRequested || Control_IsExitRequested(); }

// until the connection breaks
static Result RunConnected()
{
    if (ImGui::GetCurrentContext() == nullptr)
        Ui_Init();
    Picture_ResetTextures();
    g_HudHasMoreImages = false;
    LinkDone done = { 0, !g_Overlay.HudOff };
    while (!IsStopping()) // the overlay answers within a second
    {
        DrawRequest request;
        done.Asks120Hz = g_Asks120Hz;
        Result rc = serviceDispatchInOut(&g_Link, LinkCommand_NextRequest, done, request);
        if (R_FAILED(rc))
            return rc;
        CallOnStart(request.Menu || request.Hud || request.Describe);
        done = Draw(request);
        const MenuLeave leave = g_Overlay.Leave.exchange(MenuLeave_None);
        if (leave != MenuLeave_None && request.Menu)
            rc = serviceDispatch(&g_Link, leave == MenuLeave_Back ? LinkCommand_GoBack : LinkCommand_CloseMenu);
        if (R_FAILED(rc))
            return rc;
        if (request.Describe && g_Overlay.Info.OnDescribe != nullptr)
        {
            CopyText(done.Summary, g_Overlay.Info.OnDescribe());
            if (g_Overlay.Info.OnGetDot != nullptr)
                done.Dot = g_Overlay.Info.OnGetDot();
        }
    }
    return 0;
}

static Result Run(const OverlayInfo& info)
{
    auto& o = g_Overlay;
    o.Info = info;
    Log_SetName(info.Name);
    // or a plugin that stops because of this would leave no trace
    std::set_new_handler([]
    {
        Overlay_Log("stopped, there isn't enough memory");
        abort();
    });
    // without the service, hen ends the plugin at once
    const bool has_control = info.OnStop != nullptr;
    Handle ready = INVALID_HANDLE, control;
    Result rc = has_control ? pluginRuntimeInitializeWithService(&ready, &control) : pluginRuntimeInitialize(&ready);
    if (R_FAILED(rc))
        return rc;
    if (has_control && R_FAILED(rc = Control_Start(control, nullptr)))
    {
        pluginRuntimeExit();
        return rc;
    }
    // the console waits for this
    svcSignalEvent(ready);
    Plugin_OnReady();

    g_SafeAt = NowNs() + LogSafeNs;
    g_WasStarted = false;
    Result last_error = 0;
    bool was_connected = false;
    while (!IsStopping())
    {
        rc = Connect();
        if (R_SUCCEEDED(rc))
        {
            was_connected = true;
            last_error = 0;
            rc = RunConnected();
            Overlay_CheckClosed({});
            Disconnect();
            if (R_SUCCEEDED(rc))
                break;
            // not logged yet, the overlay also closes the connection when it only restarts
        }
        else if (rc != last_error && NowNs() >= g_SafeAt)
        {
            const char* failed = was_connected ? "lost the connection to nx2-imgui" : "can't connect to nx2-imgui, is it installed?";
            if (rc == LinkResult_WrongVersion)
                failed = "this plugin was built for another version of nx2-imgui.";
            Overlay_Log("%s 0x%x", failed, rc);
            last_error = rc;
        }
        for (const u64 end = NowNs() + ConnectIntervalNs; !IsStopping() && NowNs() < end;)
        {
            CallOnStart(false);
            svcSleepThread(StopCheckNs);
        }
    }
    if (has_control)
    {
        info.OnStop();
        Control_Stop();
    }
    if (R_SUCCEEDED(rc))
        Overlay_Log("stopped");
    Log_Exit();
    pluginRuntimeExit();
    return rc;
}

// kaihen starts plugins with a stack of 8 KB, which isn't enough for imgui
Result Overlay_Run(const OverlayInfo& info)
{
    return pluginRunWithStack([](void* context) -> int { return Run(*(const OverlayInfo*)context); }, (void*)&info, StackSize);
}
