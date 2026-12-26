// dear imgui renderer backend for nvn (switch 2), for code inside of a game.
// it draws with a queue of its own: nvn can't tell what the game left its queue in, so nothing could be put back

#pragma once
#include "imgui.h"
#ifndef IMGUI_DISABLE
#include "nvn.h"

// these return what went wrong, or NULL
IMGUI_IMPL_API const char*  ImGui_ImplNvn_Init(NvnDevice* device, NvnGetProcAddress get_function);
// also after ImGui_ImplNvn_Init failed. call it before the game ends its device
IMGUI_IMPL_API void         ImGui_ImplNvn_Shutdown();
// the picture that the game shows next. hdr_nits is for white, 0 without hdr
IMGUI_IMPL_API const char*  ImGui_ImplNvn_SetTarget(const NvnWindow* window, const NvnTexture* picture, int hdr_nits);

// that imgui should draw for. it's scaled to the game's picture, if that has an unusual one
IMGUI_IMPL_API ImVec2       ImGui_ImplNvn_GetSize();
// the last drawing can't be shown again: it was for another kind of picture, or shows textures that the game may have deleted
IMGUI_IMPL_API bool         ImGui_ImplNvn_IsOutdated();

// imgui has to be set up as in Ui_Init. after an error, only a part is drawn.
// the ImTextureID of a texture that isn't imgui's is its NvnTexture*, plus 1 to ignore its alpha. it's read right here. the
// gpu uses its memory for what the next ImGui_ImplNvn_Show draws, which can be a few pictures behind
IMGUI_IMPL_API const char*  ImGui_ImplNvn_RenderDrawData(const ImDrawData* draw_data);
// call it for each of the game's pictures, and always after ImGui_ImplNvn_RenderDrawData. don't go on after an error
IMGUI_IMPL_API const char*  ImGui_ImplNvn_Show(NvnQueue* game_queue);

#endif
