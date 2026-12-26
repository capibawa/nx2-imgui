// shows imgui from inside of a game, for LayeredFS mods. the game has to draw with nvn. use overlay.h as in a plugin,
// but without what needs the sd card. pressing both sticks opens and closes the menu.
// DrawMenu and DrawHud run on the thread that shows the game's pictures. in these, call functions of the game before
// those of imgui: newlib's printf changes register x18, which games may use.
// Overlay_Log, printf and malloc have no locks, so don't use them on other threads
#pragma once

// the last thing that was logged, empty if nothing was. also says why there are no windows
const char* Mod_GetLog();

// ImGui::Image takes the game's textures, as an NvnTexture*. the game has to keep them until the next picture, so what shows
// them is drawn again for each, DrawHud too. games often don't use a texture's alpha, or keep something else in it. this ignores it:
//
//   ImGui::Image(Mod_WithoutAlpha(texture), ImVec2(320, 180));
inline void* Mod_WithoutAlpha(void* texture) { return (char*)texture + 1; }
