#include "nx2-imgui/overlay.h"
#include "../common/clock.h"
#include "../common/draw.h"
#include "../common/link.h"
#include "../common/picture.h"
#include "../common/ui.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "log.h"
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

static void*          g_Memory;
static TransferMemory g_Shared;
static Service        g_Link;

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
    const OverlayInfo& info = g_Overlay.Info;
    if (g_Memory == nullptr)
        g_Memory = memalign(0x1000, LinkMemorySize);
    if (g_Memory == nullptr)
        return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    Result rc = OpenLink(&g_Link);
    if (R_FAILED(rc))
        return rc;
    rc = tmemCreateFromMemory(&g_Shared, g_Memory, LinkMemorySize, Perm_Rw);
    if (R_SUCCEEDED(rc))
    {
        LinkConnect in = {};
        in.Version = LinkVersion;
        in.HudIntervalMs = Overlay_GetHudIntervalMs();
        in.HasMenu = info.DrawMenu != nullptr;
        in.HasHud = info.DrawHud != nullptr;
        in.HudOutsideGames = info.HudOutsideGames;
        strncpy(in.Name, info.Name, sizeof(in.Name) - 1);
        rc = serviceDispatchIn(&g_Link, LinkCommand_Connect, in, .in_num_handles = 1, .in_handles = { g_Shared.handle });
        if (R_FAILED(rc))
            tmemClose(&g_Shared);
    }
    if (R_FAILED(rc))
        serviceClose(&g_Link);
    return rc;
}

static void Disconnect()
{
    serviceClose(&g_Link);
    tmemClose(&g_Shared);
}

// the system's letters are larger than imgui's and a bit higher, so that a small ś looks like a capital one
static void AddSystemLetters(const PlFontData& font, ImFontConfig config)
{
    static constexpr ImWchar symbols[] = { 0x2000, 0xFFFF, 0 }, wrong[] = { u'Ó', u'Ó', 0 };
    const ImVector<ImFontConfig*>& sources = ImGui::GetIO().Fonts->Fonts[0]->Sources;
    config.GlyphExcludeRanges = symbols;
    config.ExtraSizeScale = 0.8f;
    config.GlyphOffset = sources[0]->GlyphOffset;
    ImGui::GetIO().Fonts->AddFontFromMemoryTTF(font.address, font.size, sources[0]->SizePixels, &config);
    // imgui's doesn't have the accent
    sources[0]->GlyphExcludeRanges = (ImWchar*)ImMemdup(wrong, sizeof(wrong));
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
        if (R_SUCCEEDED(rc) && type == PlSharedFontType_Standard)
            AddSystemLetters(font, config);
        if (R_SUCCEEDED(rc))
            ImGui::GetIO().Fonts->AddFontFromMemoryTTF(font.address, font.size, 0.0f, &config);
        else
            Overlay_Log("can't get system font %d: 0x%x", type, rc);
    }
    // only this, the fonts stay in memory. other plugins and games need a connection too
    serviceClose(plGetServiceSession());
}

static LinkDone Draw(const DrawRequest& request)
{
    static bool too_large;
    g_Overlay.Status = request.Status;
    size_t size = 0;
    if (request.Menu || request.Hud)
    {
        if (request.Opened)
            AddSystemFonts();
        Overlay_Draw(request);
        size = Picture_Write(g_Memory, LinkMemorySize);
        if (size == 0 && !too_large)
            Overlay_Log("can't show the windows, there is too much in them");
        too_large = size == 0;
    }
    return { (u32)size, !g_Overlay.HudOff };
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
    Handle ready = INVALID_HANDLE;
    Result rc = pluginRuntimeInitialize(&ready);
    if (R_FAILED(rc))
        return rc;
    // the console waits for this
    svcSignalEvent(ready);

    const u64 log_after = NowNs() + LogSafeNs;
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
        if (rc != last_error && NowNs() >= log_after)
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
