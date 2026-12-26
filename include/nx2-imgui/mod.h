// shows imgui from inside of a game, for LayeredFS mods. the game has to draw with nvn. use overlay.h as in a plugin.
// pressing both sticks opens and closes the menu, or the MenuButtons in OverlayInfo.
// OnDrawMenu and OnDrawHud run on the thread that shows the game's pictures. in these, call functions of the game before
// those of imgui: newlib's printf changes register x18, which games may use.
// printf and malloc have no locks, so don't use them on other threads. Overlay_Log works on all of them, also in hooks.
// if there is a Name, the log is also written to /logs/<name>.log, a moment later
#pragma once
#ifndef R_SUCCEEDED // exlaunch has a copy of this in lib.hpp, include that first
#include <switch.h>
#endif

// the last thing that was logged, empty if nothing was. also says why there are no windows
const char* Mod_GetLog();
// a window with the last 2048 lines that were logged. call it in OnDrawMenu, like ImGui::ShowDemoWindow
void Mod_ShowLogWindow(bool* open = nullptr);

// for a mod that pauses the game by keeping it in nvnQueuePresentTexture, after the picture was shown. true if the windows
// need another picture, so the game has to make one. until then, call it for each picture of the screen
bool Mod_NeedsPicture();

// ImGui::Image takes the game's textures, as an NvnTexture*. the game has to keep them until the next picture, and
// their memory until the gpu has drawn this one, which can be a few pictures later. what shows them is drawn again for each
// picture, OnDrawHud too. games often don't use a texture's alpha, or keep something else in it. this ignores it:
//
//   ImGui::Image(Mod_WithoutAlpha(texture), ImVec2(320, 180));
inline void* Mod_WithoutAlpha(void* texture) { return (char*)texture + 1; }

// files on the sd card, like "/my-mod/values.bin". use these on any thread once Overlay_OpenSdCard worked. Overlay_Run
// calls that if there is a Name. the thread waits for the sd card, so the game can stutter if it's the one that draws.
// fopen doesn't work in mods, and to replace a whole file there's Overlay_ReplaceFile. that and Mod_AppendFile create
// missing folders

static constexpr Result Mod_FileNotFound = 0x202;
// at most size bytes from the start. file_size is of the whole file
Result Mod_ReadFile(const char* path, void* out, size_t size, u64* file_size);
// adds to the end, and creates the file if needed
Result Mod_AppendFile(const char* path, const void* data, size_t size);
