// the touch screen, for input.cpp and mod.cpp
#pragma once
#include "../common/input.h"

// replaces the links of games that use it
void Touch_Init();
// call it on a thread of the game, once it runs. turns the touch screen on if the game doesn't
void Touch_Start();
void Touch_Read(InputState& in);
void Touch_Block(bool block);
