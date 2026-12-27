// the joy-con 2 mouse, for input.cpp and mod.cpp
#pragma once
#include "../common/input.h"

// replaces the links of games that use it
void Mouse_Init();
// call it on a thread of the game while the menu is open. turns the mouse on if the game doesn't
void Mouse_Start();
// nothing while the menu is closed
void Mouse_Read(InputState& in);
void Mouse_Block(bool block);
