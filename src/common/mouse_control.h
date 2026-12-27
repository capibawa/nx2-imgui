// the joy-con 2 as a mouse, the same for the overlay and mods
#pragma once
#include "input.h"
#include <math.h>
#include <stdlib.h>

static constexpr u64 MouseIdleMs = 2000;

struct MousePosition
{
    bool  IsKnown, IsTracked; // on a surface. it jumps when a joy-con is detached
    float X, Y; // 1280x720
};

struct MouseInput
{
    bool  Left, Right;
    float Wheel; // the stick, -1 to 1
};

// takes what belongs to the mouse out of the rest of the input
inline MouseInput Mouse_Take(InputState& in)
{
    if (in.Mouse == MouseSide_None)
        return {};
    const bool is_left = in.Mouse == MouseSide_Left;
    const u64 left = is_left ? HidNpadButton_ZL : HidNpadButton_ZR, right = is_left ? HidNpadButton_L : HidNpadButton_R;
    HidAnalogStickState& stick = is_left ? in.StickL : in.StickR;
    const MouseInput mouse = { (in.Buttons & left) != 0, (in.Buttons & right) != 0, (float)stick.y / JOYSTICK_MAX };
    in.Buttons &= ~(left | right | (is_left ? HidNpadButton_StickL : HidNpadButton_StickR));
    stick = {};
    return mouse;
}

// decides if a joy-con 2 is used as a mouse. only movement on a surface turns it on. touching, using the rest of the
// controller or doing nothing turns it off
struct MouseControl
{
    // found is for the left and the right one. sets the mouse in in
    void Update(InputState& in, const MousePosition (&found)[2], u64 now_ms)
    {
        InputState rest = in;
        rest.Mouse = Side;
        const MouseInput mouse = Mouse_Take(rest);
        const auto is_used = [](HidAnalogStickState stick) { return abs(stick.x) > StickMin || abs(stick.y) > StickMin; };
        const bool is_rest_used = in.Touching || (rest.Buttons & UsedButtons) != 0 || is_used(rest.StickL) || is_used(rest.StickR);
        if (is_rest_used)
            Side = MouseSide_None;
        MouseSide moved = MouseSide_None;
        for (int i = 0; i < 2; i++)
        {
            const MouseSide side = (MouseSide)(MouseSide_Left + i);
            const float distance = fabsf(found[i].X - From[i].X) + fabsf(found[i].Y - From[i].Y);
            // the one that is in use wins
            if (found[i].IsTracked && From[i].IsKnown && !is_rest_used && distance > (side == Side ? 0 : MinMove) && (moved == MouseSide_None || side == Side))
                moved = side;
        }
        for (int i = 0; i < 2; i++)
            if (!found[i].IsTracked || !From[i].IsKnown || is_rest_used || moved != MouseSide_None)
                From[i] = found[i];
        if (moved != MouseSide_None)
            Side = moved;
        if (moved != MouseSide_None || mouse.Left || mouse.Right || fabsf(mouse.Wheel) * JOYSTICK_MAX > StickMin)
            ActiveAt = now_ms;
        if (Side == MouseSide_None)
            return;
        const MousePosition& position = found[Side - MouseSide_Left];
        if (now_ms - ActiveAt > MouseIdleMs || !position.IsKnown)
        {
            Side = MouseSide_None;
            return;
        }
        in.Mouse = Side;
        in.MouseX = position.X;
        in.MouseY = position.Y;
    }

private:
    static constexpr int   StickMin = JOYSTICK_MAX / 4;
    static constexpr float MinMove = 16; // or a hand that rests on it hides the highlight while the other one uses the d-pad
    // the ones after it are the directions of the sticks, and sl and sr, which can touch the surface
    static constexpr u64   UsedButtons = 2 * HidNpadButton_Down - 1;

    MouseSide     Side = MouseSide_None;
    MousePosition From[2] = {}; // where the last movement ended
    u64           ActiveAt = 0;
};
