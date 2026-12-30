#include "nx2-imgui/notify.h"
#include "link.h"

// a session of its own, so that it works on any thread and without Overlay_Run. they are rare, and hen only has 16 sessions
Result Overlay_Notify(const OverlayNotification& notification)
{
    LinkNotification in = {};
    in.DurationMs = notification.DurationMs;
    in.Type = notification.Type;
    Link_CopyText(in.Title, notification.Title);
    Link_CopyText(in.Text, notification.Text);
    Service link;
    Result rc = Link_Open(&link);
    if (R_FAILED(rc))
        return rc;
    rc = serviceDispatchIn(&link, LinkCommand_Notify, in);
    serviceClose(&link);
    return rc;
}
