// controllers, touch, the joy-con 2 mouse and the system buttons
#pragma once
#include <switch.h>

// the joy-con 2 that is used as a mouse
enum MouseSide : u8 { MouseSide_None, MouseSide_Left, MouseSide_Right };

struct InputState
{
    u64                 Buttons;
    HidAnalogStickState StickL, StickR;
    bool                Touching;
    float               TouchX, TouchY; // 1280x720
    bool                Home, Power, Capture;
    bool                Chat; // c, once it was down for 225 ms
    // its buttons and stick are still in the ones above, see mouse_control.h. the last fields, LinkVersion_NoMouse doesn't have them
    MouseSide           Mouse;
    float               MouseX, MouseY; // 1280x720
};

// the menu is for all controllers together
inline void Input_Add(InputState& in, u64 buttons, HidAnalogStickState left, HidAnalogStickState right)
{
    in.Buttons |= buttons;
    in.StickL = { in.StickL.x + left.x, in.StickL.y + left.y };
    in.StickR = { in.StickR.x + right.x, in.StickR.y + right.y };
}

// src/overlay reads them from the system, and src/mod gets them from the game's sdk

Result     Input_Init();
InputState Input_Read();
// only in src/mod, for when the game doesn't read them. false if none is connected, as far as the game has looked
bool       Input_Refresh();
// takes the input from other programs, or gives it back. a program that comes to the front
// gets it back by itself, so call it regularly
void       Input_Block(bool block);
