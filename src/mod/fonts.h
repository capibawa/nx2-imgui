// the console's fonts, for characters that imgui's doesn't have. they come from the game's sdk, as a process can only connect to sm: once
#pragma once

// looks for them until it has them, or can't get them. it calls the game's functions, so call it before those of imgui
void Fonts_Update();
// call it after Ui_Init()
void Fonts_AddNew();
