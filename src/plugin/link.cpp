#include "../common/link.h"
#include <kaihen.h>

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
