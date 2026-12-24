// sets up imgui, the same for all plugins
#pragma once
#include "imgui.h"
#include "link.h"

void Ui_Init();
void Ui_NewFrame(const InputState& in, const OverlayStatus& status);
// instead of ImGui::Render()
void Ui_Render();
// a window that fits what is in it is one picture late
bool Ui_HasOldSizes();
// the font texture is full, but it gets more space for the next picture
bool Ui_HasMissingLetters();
// all of the above. draws again if a window needs another size, or it would flash, and if letters are missing
template<typename F> void Ui_Draw(const InputState& in, const OverlayStatus& status, F&& draw)
{
    Ui_NewFrame(in, status);
    draw();
    if (Ui_HasOldSizes() || Ui_HasMissingLetters())
    {
        ImGui::EndFrame();
        Ui_NewFrame(in, status);
        draw();
    }
    Ui_Render();
}
// after a break. forgets what was held and how long it took
void Ui_Reopen();
