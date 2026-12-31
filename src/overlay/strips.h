// draws pictures with one or two threads
#pragma once
#include "../common/raster.h"
#include "screen.h"

// starts the second thread. without it, one draws everything
Result Strips_Init();
using StripCopy = void (*)(ScreenStrip& strip, int x0, int y0, int x1, int y1);
// into the buffer from Screen_GetBuffer, or wherever copy puts it. both threads call that
void   Strips_Draw(const RasterTarget& target, const RasterScene& scene, const RasterChanges& changes, ScreenStrip* strips, StripCopy copy = Screen_Copy);
