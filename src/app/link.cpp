#include "../common/link.h"
#include <kaihen.h>

Result Link_OpenHen(Service* out)
{
    // hbloader's, so it stays open
    Service ro;
    const Result rc = kaihenGetRoSession(&ro);
    return R_SUCCEEDED(rc) ? kaihenOpenHomebrewSession(&ro, out) : rc;
}
