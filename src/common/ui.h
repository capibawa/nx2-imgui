// sets up imgui, the same for the overlay, plugins and mods
#pragma once
#include "imgui.h"
#include "keyboard.h"
#include "input.h"
#include "nx2-imgui/overlay.h"

// the console's fonts, with its numbers
enum SystemFont { SystemFont_Standard, SystemFont_ChineseSimplified, SystemFont_ExtChineseSimplified, SystemFont_ChineseTraditional, SystemFont_Korean, SystemFont_Nintendo };
// a character comes from the first one that has it
static constexpr SystemFont SystemFonts[] =
{
    SystemFont_Standard, SystemFont_Nintendo, SystemFont_ChineseSimplified, SystemFont_ExtChineseSimplified, SystemFont_ChineseTraditional, SystemFont_Korean,
};

void Ui_Init();
// for characters that imgui's font doesn't have, like in the names of games. add them in the order of SystemFonts. the data isn't copied
void Ui_AddSystemFont(SystemFont type, void* data, int size);
void Ui_NewFrame(InputState in, const OverlayStatus& status);
// instead of ImGui::Render()
void Ui_Render();
// a window that fits what is in it is one picture late
bool Ui_HasOldSizes();
// the font texture is full, but it gets more space for the next picture
bool Ui_HasMissingLetters();
// the font texture got larger in this picture. what was drawn before that needs the old one too, or even more of them
bool Ui_HasOldTexture();
// the d-pad's button in the direction of a stick. last is what it returned before, that one takes less to stay, or a stick
// that rests at the limit would press it again and again
u64 Ui_GetDirection(HidAnalogStickState stick, u64 last);
// all of the above. draws again if a window needs another size, or it would flash, and if the font texture isn't right yet
template<typename F> void Ui_Draw(const InputState& in, const OverlayStatus& status, F&& draw)
{
    const InputState left = Keyboard_Update(in);
    const auto draw_all = [&]
    {
        Ui_NewFrame(left, status);
        draw();
        Keyboard_Draw();
    };
    draw_all();
    if (Ui_HasOldSizes() || Ui_HasMissingLetters() || Ui_HasOldTexture())
    {
        ImGui::EndFrame();
        draw_all();
    }
    Ui_Render();
}
// after a break. forgets what was held and how long it took
void Ui_Reopen();
