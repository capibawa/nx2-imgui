// draws pictures with one or two threads
#pragma once
#include "../common/raster.h"
#include "screen.h"

// starts the second thread. without it, one draws everything
Result Strips_Init();
// into the buffer from Screen_GetBuffer
void   Strips_Draw(const RasterTarget& target, const RasterScene& scene, const RasterChanges& changes, ScreenStrip* strips);
