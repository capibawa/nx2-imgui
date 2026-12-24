#include "overlay.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "link.h"
#include "log.h"
#include "picture.h"
#include "ui.h"
#include <atomic>
#include <kaihen.h>
#include <kaihen/plugin.h>
#include <malloc.h>
#include <string.h>

extern "C"
{
    u32 __nx_applet_type = AppletType_None;
    // a plugin can define its own, a multiple of 2 MB
    __attribute__((weak)) size_t __nx_heap_size = 0x600000;
    void __appInit() {}
    void __appExit() {}
}

static constexpr u64 ConnectIntervalNs = 3000000000;
static constexpr u32 DefaultHudIntervalMs = 500;

static struct
{
    OverlayInfo       Info;
    OverlayStatus     Status;
    std::atomic<bool> StopRequested, HudOff;
    void*             Memory;
    TransferMemory    Shared;
    Service           Link;
} g_Overlay;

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

static Result Connect()
{
    auto& o = g_Overlay;
    if (o.Memory == nullptr)
        o.Memory = memalign(0x1000, LinkMemorySize);
    if (o.Memory == nullptr)
        return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    Result rc = OpenLink(&o.Link);
    if (R_FAILED(rc))
        return rc;
    rc = tmemCreateFromMemory(&o.Shared, o.Memory, LinkMemorySize, Perm_Rw);
    if (R_SUCCEEDED(rc))
    {
        LinkConnect in = {};
        in.Version = LinkVersion;
        in.HudIntervalMs = o.Info.HudIntervalMs != 0 ? o.Info.HudIntervalMs : DefaultHudIntervalMs;
        in.HasMenu = o.Info.DrawMenu != nullptr;
        in.HasHud = o.Info.DrawHud != nullptr;
        in.HudOutsideGames = o.Info.HudOutsideGames;
        strncpy(in.Name, o.Info.Name, sizeof(in.Name) - 1);
        rc = serviceDispatchIn(&o.Link, LinkCommand_Connect, in, .in_num_handles = 1, .in_handles = { o.Shared.handle });
        if (R_FAILED(rc))
            tmemClose(&o.Shared);
    }
    if (R_FAILED(rc))
        serviceClose(&o.Link);
    return rc;
}

static void Disconnect()
{
    serviceClose(&g_Overlay.Link);
    tmemClose(&g_Overlay.Shared);
}

// for characters that imgui's font doesn't have, like in the names of games. not earlier, the console can still be starting
static void AddSystemFonts()
{
    static bool was_tried;
    if (was_tried)
        return;
    was_tried = true;
    static constexpr PlSharedFontType types[] =
    {
        PlSharedFontType_Standard, PlSharedFontType_NintendoExt, PlSharedFontType_ChineseSimplified,
        PlSharedFontType_ExtChineseSimplified, PlSharedFontType_ChineseTraditional, PlSharedFontType_KO,
    };
    Result rc = plInitialize(PlServiceType_User);
    if (R_FAILED(rc))
        return Overlay_Log("can't get the system fonts: 0x%x", rc);
    ImFontConfig config;
    config.MergeMode = config.PixelSnapH = true;
    config.FontDataOwnedByAtlas = false;
    for (const PlSharedFontType type : types)
    {
        PlFontData font;
        rc = plGetSharedFontByType(&font, type);
        if (R_SUCCEEDED(rc))
            ImGui::GetIO().Fonts->AddFontFromMemoryTTF(font.address, font.size, 0.0f, &config);
        else
            Overlay_Log("can't get system font %d: 0x%x", type, rc);
    }
    // only this, the fonts stay in memory. other plugins and games need a connection too
    serviceClose(plGetServiceSession());
}

static LinkDone Draw(const LinkRequest& request)
{
    static bool too_large;
    auto& o = g_Overlay;
    o.Status = request.Status;
    if (!request.Menu && !request.Hud)
        return { 0, !o.HudOff };
    if (request.Opened)
    {
        AddSystemFonts();
        // or characters that aren't shown anymore fill it up, and imgui aborts
        if (ImFontAtlas* fonts = ImGui::GetIO().Fonts; fonts->TexData->Height == fonts->TexMaxHeight)
            ImFontAtlasBuildDiscardBakes(fonts, 0);
        Ui_Reopen();
    }
    Ui_Draw(request.Input, request.Status, [&]
    {
        if (request.Hud)
            o.Info.DrawHud();
        if (request.Menu)
            o.Info.DrawMenu();
    });
    const size_t size = Picture_Write(o.Memory, LinkMemorySize);
    if (size == 0 && !too_large)
        Overlay_Log("can't show the windows, there is too much in them");
    too_large = size == 0;
    return { (u32)size, !o.HudOff };
}

// until the connection breaks
static Result RunConnected()
{
    if (ImGui::GetCurrentContext() == nullptr)
        Ui_Init();
    Picture_ResetTextures();
    LinkDone done = { 0, !g_Overlay.HudOff };
    while (!g_Overlay.StopRequested)
    {
        LinkRequest request;
        const Result rc = serviceDispatchInOut(&g_Overlay.Link, LinkCommand_NextRequest, done, request);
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
    Handle ready = INVALID_HANDLE;
    Result rc = pluginRuntimeInitialize(&ready);
    if (R_FAILED(rc))
        return rc;
    // the console waits for this
    svcSignalEvent(ready);

    const u64 log_after = armTicksToNs(armGetSystemTick()) + LogSafeNs;
    Result last_error = 0;
    while (!o.StopRequested)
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
        if (rc != last_error && armTicksToNs(armGetSystemTick()) >= log_after)
        {
            Overlay_Log("%s 0x%x", failed, rc);
            last_error = rc;
        }
        svcSleepThread(ConnectIntervalNs);
    }
    if (R_SUCCEEDED(rc))
        Overlay_Log("stopped");
    Log_Exit();
    pluginRuntimeExit();
    return rc;
}

void Overlay_Stop() { g_Overlay.StopRequested = true; }
void Overlay_SetHudShown(bool shown) { g_Overlay.HudOff = !shown; }
bool Overlay_IsHudShown() { return !g_Overlay.HudOff; }
const OverlayStatus& Overlay_GetStatus() { return g_Overlay.Status; }
