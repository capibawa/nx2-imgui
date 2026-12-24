// built from helper/

#include "install.h"

static constexpr u8 Data[] =
{
#embed <cheats_helper.nso>
};
const HelperFile CheatHelper = { Data, sizeof(Data), APP_VERSION };
