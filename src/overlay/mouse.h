// the joy-con 2 mouse, for input.cpp
#pragma once
#include "../common/input.h"

// the console has a pointer of its own for overlays, so the one of the game stays as it is. call it regularly while the menu
// is open, it tries again if something failed
void Mouse_Start();
void Mouse_Stop();
void Mouse_Read(InputState& in);
