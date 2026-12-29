// built from counter/

#include "game_counter.h"

static constexpr u8 Data[] =
{
#embed <frame_counter.nso>
};
const CounterFile FrameCounterFile = { Data, sizeof(Data) };
