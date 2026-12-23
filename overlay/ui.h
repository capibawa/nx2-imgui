// sets up imgui, the same for all plugins
#pragma once
#include "link.h"

void Ui_Init();
void Ui_NewFrame(const InputState& in, const OverlayStatus& status);
// instead of ImGui::Render()
void Ui_Render();
// after a break. forgets what was held and how long it took
void Ui_Reopen();
