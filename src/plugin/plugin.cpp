#include "nx2-imgui/overlay.h"
#include "../common/clock.h"
#include "../common/draw.h"
#include "../common/link.h"
#include "../common/picture.h"
#include "../common/ui.h"
#include "control.h"
#include "heap.h"
#include "imgui.h"
#include "log.h"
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

static constexpr u64 ConnectIntervalNs = 3000000000, StopCheckNs = 100000000;
static constexpr size_t OpenSize = 0x80000; // a new size of the font takes 400 KB

struct PictureMemory
{
    void*          Data;
    TransferMemory Handle;
};

static PictureMemory g_Shared;
static Service      g_Link;

Result Link_OpenHen(Service* out)
{
    Service ro;
    Result rc = smGetService(&ro, "ldr:ro");
    if (R_FAILED(rc))
        return rc;
    rc = kaihenAttachProcess(&ro);
    if (R_SUCCEEDED(rc))
        rc = kaihenOpenHomebrewSession(&ro, out);
    serviceClose(&ro);
    return rc;
}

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
        strncpy(in.Name, info.Name, sizeof(in.Name) - 1);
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

// not earlier, the console can still be starting
static void AddSystemFonts()
{
    static bool was_tried;
    if (was_tried)
        return;
    was_tried = true;
    Result rc = plInitialize(PlServiceType_User);
    if (R_FAILED(rc))
        return Overlay_Log("can't get the system fonts: 0x%x", rc);
    for (const SystemFont type : SystemFonts)
    {
        PlFontData font;
        rc = plGetSharedFontByType(&font, (PlSharedFontType)type);
        if (R_SUCCEEDED(rc))
            Ui_AddSystemFont(type, font.address, font.size);
        else
            Overlay_Log("can't get system font %d: 0x%x", type, rc);
    }
    // only this, the fonts stay in memory. other plugins and games need a connection too
    serviceClose(plGetServiceSession());
}

// imgui can't go on without memory, so better don't open the menu or the hud
static bool CanOpen()
{
    static bool was_logged;
    const bool has_room = Heap_HasRoom(OpenSize);
    if (!has_room && !was_logged)
        Overlay_Log("can't open, there isn't enough memory. stop another plugin");
    was_logged = !has_room;
    return has_room;
}

static LinkDone Draw(DrawRequest request)
{
    static bool is_hud_refused, is_menu_refused; // a hud goes on if only the menu can't open
    static bool was_too_large;
    static Result last_error;
    g_Overlay.Status = request.Status;
    size_t size = 0;
    if (request.Menu || request.Hud)
    {
        bool& is_refused = request.Menu ? is_menu_refused : is_hud_refused;
        request.Opened |= is_refused;
        is_refused = request.Opened && !CanOpen();
        if (is_refused)
            return { 0, !g_Overlay.HudOff, LinkProblem_NoMemory };
        if (request.Opened)
            AddSystemFonts();
        Overlay_Draw(request);
        const size_t needed = Picture_GetSize();
        const bool too_large = needed > LinkMaxMemorySize;
        if (too_large && !was_too_large)
            Overlay_Log("can't show the windows, there is too much in them");
        was_too_large = too_large;
        if (too_large)
            return { 0, !g_Overlay.HudOff, LinkProblem_TooLarge };
        const Result rc = needed > g_Shared.Handle.size ? ShareMore(needed) : 0;
        if (R_FAILED(rc) && rc != last_error)
            Overlay_Log("can't share enough memory for the windows: 0x%x", rc);
        last_error = rc;
        if (R_FAILED(rc))
            return { 0, !g_Overlay.HudOff, LinkProblem_NoMemory };
        size = Picture_Write(g_Shared.Data, g_Shared.Handle.size);
    }
    return { (u32)size, !g_Overlay.HudOff };
}

static bool IsStopping() { return g_Overlay.StopRequested || Control_IsExitRequested(); }

// until the connection breaks
static Result RunConnected()
{
    if (ImGui::GetCurrentContext() == nullptr)
        Ui_Init();
    Picture_ResetTextures();
    LinkDone done = { 0, !g_Overlay.HudOff };
    while (!IsStopping()) // the overlay answers within a second, or the time between two huds
    {
        DrawRequest request;
        const Result rc = serviceDispatchInOut(&g_Link, LinkCommand_NextRequest, done, request);
        if (R_FAILED(rc))
            return rc;
        done = Draw(request);
    }
    return 0;
}

Result Overlay_Run(const OverlayInfo& info)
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

    const u64 log_after = NowNs() + LogSafeNs;
    Result last_error = 0;
    while (!IsStopping())
    {
        const char* failed = "can't connect to nx2-imgui, is it installed?";
        rc = Connect();
        if (rc == LinkResult_WrongVersion)
            failed = "this plugin was built for another version of nx2-imgui.";
        if (R_SUCCEEDED(rc))
        {
            rc = RunConnected();
            Disconnect();
            failed = "lost the connection to nx2-imgui";
        }
        if (R_SUCCEEDED(rc))
            break;
        if (rc != last_error && NowNs() >= log_after)
        {
            Overlay_Log("%s 0x%x", failed, rc);
            last_error = rc;
        }
        for (const u64 end = NowNs() + ConnectIntervalNs; !IsStopping() && NowNs() < end;)
            svcSleepThread(StopCheckNs);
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
