#include "fonts.h"
#include "../common/ui.h"
#include "nx2-imgui/links.h"

static struct
{
    bool   WasTried, IsLoading, IsNew;
    int  (*GetState)(int type); // 1 once it's loaded
    void* (*GetAddress)(int type);
    size_t (*GetSize)(int type);
    void*  Addresses[IM_COUNTOF(SystemFonts)];
    size_t Sizes[IM_COUNTOF(SystemFonts)];
} g_Fonts;

template <typename F> static bool Find(F*& function, const char* name)
{
    function = (F*)Links_Find(name);
    if (function == nullptr)
        Overlay_Log("no system fonts, the game's sdk doesn't have %s", name);
    return function != nullptr;
}

// the game would end if nn::pl couldn't open it
static bool CanOpenService()
{
    Result (*initialize)(), (*finalize)(), (*get_service)(Handle*, const char* name, size_t name_size);
    if (!Find(initialize, "_ZN2nn2sm10InitializeEv") || !Find(finalize, "_ZN2nn2sm8FinalizeEv") ||
        !Find(get_service, "_ZN2nn2sm16GetServiceHandleEPNS_3svc6HandleEPKcm"))
        return false;
    Result rc = initialize();
    if (R_SUCCEEDED(rc))
    {
        Handle service;
        rc = get_service(&service, "pl:u", 4);
        if (R_SUCCEEDED(rc))
            svcCloseHandle(service);
        finalize();
    }
    if (R_FAILED(rc))
        Overlay_Log("no system fonts, the game can't open pl:u: 0x%x", rc);
    return R_SUCCEEDED(rc);
}

static bool Start()
{
    auto& g = g_Fonts;
    if (!Find(g.GetState, "_ZN2nn2pl22GetSharedFontLoadStateENS0_14SharedFontTypeE") ||
        !Find(g.GetAddress, "_ZN2nn2pl20GetSharedFontAddressENS0_14SharedFontTypeE") ||
        !Find(g.GetSize, "_ZN2nn2pl17GetSharedFontSizeENS0_14SharedFontTypeE") || !CanOpenService())
        return false;
    // does nothing in newer sdks
    if (const auto load = (void (*)(int type))Links_Find("_ZN2nn2pl21RequestSharedFontLoadENS0_14SharedFontTypeE"))
        for (const SystemFont type : SystemFonts)
            load(type);
    return true;
}

void Fonts_Update()
{
    auto& g = g_Fonts;
    if (!g.WasTried)
        g.IsLoading = Start();
    g.WasTried = true;
    if (!g.IsLoading)
        return;
    for (const SystemFont type : SystemFonts)
        if (g.GetState(type) != 1)
            return;
    for (int i = 0; i < IM_COUNTOF(SystemFonts); i++)
    {
        g.Addresses[i] = g.GetAddress(SystemFonts[i]);
        g.Sizes[i] = g.GetSize(SystemFonts[i]);
    }
    g.IsLoading = false;
    g.IsNew = true;
}

void Fonts_AddNew()
{
    auto& g = g_Fonts;
    if (!g.IsNew)
        return;
    g.IsNew = false;
    for (int i = 0; i < IM_COUNTOF(SystemFonts); i++)
        Ui_AddSystemFont(SystemFonts[i], g.Addresses[i], (int)g.Sizes[i]);
}
