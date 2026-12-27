#include "system_fonts.h"
#include "../common/ui.h"
#include "log.h"

void SystemFonts_Add()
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
