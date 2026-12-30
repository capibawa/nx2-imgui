#include "../common/link.h"
#include "service.h"
#include <kaihen.h>

Result Link_OpenHen(Service* out)
{
    Service ro;
    Result rc = Service_OpenRo(&ro);
    if (R_FAILED(rc))
        return rc;
    rc = kaihenOpenHomebrewSession(&ro, out);
    serviceClose(&ro);
    return rc;
}
