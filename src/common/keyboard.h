// a keyboard for all text fields, plugins and mods can't open the system's. it opens when a field gets the focus
#pragma once
#include "imgui.h"
#include "input.h"

// call it before ImGui::NewFrame(). returns the input that is left for the windows, none while the keyboard needs it
InputState Keyboard_Update(const InputState& all);
// call it after the windows, it's drawn on top of them
void Keyboard_Draw();
// forgets what was typed
void Keyboard_Close();
