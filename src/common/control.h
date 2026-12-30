// decides when the menu is on screen, and who gets the input
#pragma once

struct MenuInput
{
    bool Combo;  // the buttons that open it are down
    bool Any;    // any button or touch is down, see Input_IsHeld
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
