// decides when the hud is on screen
#pragma once
#include <stdint.h>

struct HudInput
{
    uint64_t Now; // ms
    bool     Home, Power, B, Touching;
    float    TouchX;      // 0 to 1280
    bool     MenuOpen;    // our own
};

// the hud would cover the system's menus, and nothing says when they are open.
// so this follows the buttons that open and close them
struct HudGate
{
    static constexpr uint64_t SettleMs = 3000;  // until it's known what is in front
    static constexpr uint64_t HoldMs = 500;     // opens quick settings or the power menu
    static constexpr uint64_t CloseMs = 500;    // for them to disappear
    static constexpr float    PanelLeft = 797;  // of quick settings

    bool Visible = false;

    void Hide(uint64_t now) { HiddenUntil = now + SettleMs; }

    void Update(const HudInput& in)
    {
        const bool button = in.Home || in.Power;
        if (button)
        {
            Hide(in.Now);
            if (!WasButton)
            {
                ButtonSince = in.Now;
                // the press that closes the menu doesn't open it again
                CanOpenMenu = !SystemMenuOpen;
                SystemMenuOpen = false;
            }
            else if (CanOpenMenu && in.Now - ButtonSince >= HoldMs)
            {
                SystemMenuOpen = true;
                CanOpenMenu = false;
            }
        }
        WasButton = button;

        if (SystemMenuOpen && !button)
        {
            if (in.Touching)
                TouchOutside = (TouchOutside || !WasTouching) && in.TouchX < PanelLeft;
            if ((in.B && !WasB) || (!in.Touching && WasTouching && TouchOutside))
            {
                SystemMenuOpen = false;
                HiddenUntil = in.Now + CloseMs;
            }
        }
        SystemMenuOpen &= !in.MenuOpen;
        WasB = in.B;
        WasTouching = in.Touching;
        TouchOutside = TouchOutside && in.Touching;
        Visible = !SystemMenuOpen && in.Now >= HiddenUntil;
    }

private:
    uint64_t HiddenUntil = 0;
    uint64_t ButtonSince = 0;
    bool     WasButton = false, WasB = false, WasTouching = false;
    bool     CanOpenMenu = false, SystemMenuOpen = false, TouchOutside = false;
};
