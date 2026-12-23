// decides when the menu and the hud are on screen, and who gets the input
#pragma once
#include <stdint.h>

struct MenuInput
{
    bool Combo;  // all buttons of the open combo are down
    bool Any;    // any button or touch is down
    bool System; // home or power is down
};

struct MenuControl
{
    bool Open = false;
    bool BlockGame = false; // keep input away from the game
    bool PassInput = false; // give input to imgui

    void Update(const MenuInput& in)
    {
        const bool toggle = in.Combo && !WasCombo;
        WasCombo = in.Combo;
        if (toggle)
        {
            Open = !Open;
            WaitRelease = true;
        }
        if (in.System)
        {
            Open = false;
            // the system's menus need the input right away
            BlockGame = false;
            WaitRelease = false;
        }
        if (!in.Any)
            WaitRelease = false;
        // after closing, the game must not see the buttons that closed it
        BlockGame = Open || (BlockGame && in.Any);
        PassInput = Open && !WaitRelease;
    }

    void Close() { Open = PassInput = false; }

    // until all buttons are released, for when something else gets the input
    void HoldInput()
    {
        WaitRelease = true;
        PassInput = false;
    }

private:
    bool WasCombo = false;
    bool WaitRelease = false;
};

struct HudInput
{
    uint64_t Now; // ms
    bool     Home, Power, B, Touching;
    float    TouchX;      // 0 to 1280
    bool     GameInFront; // can be a few seconds late
    bool     MenuOpen;    // our own
};

// the hud would cover the system's menus, and nothing says when they are open.
// so this follows the buttons that open and close them
struct HudGate
{
    static constexpr uint64_t SettleMs = 3000;  // until GameInFront is right again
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
        Visible = in.GameInFront && !SystemMenuOpen && in.Now >= HiddenUntil;
    }

private:
    uint64_t HiddenUntil = 0;
    uint64_t ButtonSince = 0;
    bool     WasButton = false, WasB = false, WasTouching = false;
    bool     CanOpenMenu = false, SystemMenuOpen = false, TouchOutside = false;
};
