#include "service.h"
#include "nx2-imgui/links.h"
#include "nx2-imgui/overlay.h"
#include <kaihen.h>
#include <string.h>

Result Service_Open(Service* out, const char* name)
{
    const auto initialize = (Result (*)())Links_Find("_ZN2nn2sm10InitializeEv");
    const auto finalize = (Result (*)())Links_Find("_ZN2nn2sm8FinalizeEv");
    const auto get_handle = (Result (*)(Handle*, const char* name, size_t size))Links_Find("_ZN2nn2sm16GetServiceHandleEPNS_3svc6HandleEPKcm");
    if (initialize == nullptr || finalize == nullptr || get_handle == nullptr)
    {
        Overlay_Log("can't open %s, the game's sdk has no nn::sm", name);
        return MAKERESULT(Module_Libnx, LibnxError_NotFound);
    }
    Result rc = initialize();
    if (R_SUCCEEDED(rc))
    {
        Handle session;
        rc = get_handle(&session, name, strlen(name));
        if (R_SUCCEEDED(rc))
            serviceCreate(out, session);
        finalize();
    }
    if (R_FAILED(rc))
        Overlay_Log("the game can't open %s: 0x%x", name, rc);
    return rc;
}

Result Service_OpenRo(Service* out)
{
    Result rc = Service_Open(out, "ldr:ro");
    if (R_FAILED(rc))
        return rc;
    rc = kaihenAttachProcess(out);
    if (R_FAILED(rc))
    {
        serviceClose(out);
        Overlay_Log("kaihen can't attach to the game: 0x%x", rc);
    }
    return rc;
}
