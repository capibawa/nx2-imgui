// built from module/

#include "modules.h"

static constexpr u8 Data[] =
{
#embed <game_speed.nso>
};
const ModuleFile SpeedModule = { Data, sizeof(Data) };
