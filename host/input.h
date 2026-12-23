// controllers, touch and the system buttons
#pragma once
#include "link.h"

Result     Input_Init();
void       Input_Exit();
InputState Input_Read();
// once it's safe to use the log
void       Input_LogProblems();

// takes the input from other programs, or gives it back. a program that comes to the front
// gets it back by itself, so call it regularly
void Input_Block(bool block);
