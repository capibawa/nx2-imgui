// built from module/

#include "modules.h"

static constexpr u8 Data[] =
{
#embed <game_tuner.nso>
};
const ModuleFile SpeedModule = { Data, sizeof(Data) };
