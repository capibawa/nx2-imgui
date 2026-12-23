// controllers, touch and the system buttons
#pragma once
#include <switch.h>

struct InputState
{
    u64                 Buttons;
    HidAnalogStickState StickL, StickR;
    bool                Touching;
    float               TouchX, TouchY; // 1280x720
    bool                Home, Power, Capture;
};

Result     Input_Init();
void       Input_Exit();
InputState Input_Read();

// takes the input from other programs, or gives it back. a program that comes to the front
// gets it back by itself, so call it regularly
void Input_Block(bool block);
