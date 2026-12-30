// decides when the hud is on screen
#pragma once
#include <algorithm>
#include <stdint.h>

// home and power can open another program in front of the game, and the console only says so a second or two later.
// so the hud hides when they are pressed. holding them only opens a menu above the game, which the hud doesn't hide
struct HudGate
{
    static constexpr uint64_t SettleMs = 3000; // until it's known what is in front
    static constexpr uint64_t HoldMs = 500;    // opens quick settings or the power menu

    bool Visible = false;

    void Hide(uint64_t since) { HiddenUntil = std::max(HiddenUntil, since + SettleMs); }

    void Update(uint64_t now, bool button)
    {
        if (button && !WasButton)
            ButtonSince = now;
        WasButton = button;
        if (button)
            HiddenUntil = now - ButtonSince < HoldMs ? now + SettleMs : now;
        Visible = now >= HiddenUntil;
    }

private:
    uint64_t HiddenUntil = 0;
    uint64_t ButtonSince = 0;
    bool     WasButton = false;
};
