// dear imgui renderer backend for nvn (switch 2), for code inside of a game
// drawing with the gpu would need shaders in a format of nvn's own. so the cpu draws, with src/common/raster.cpp, and the gpu
// copies the windows into the game's picture. these copies can't blend, so nothing is see-through

#pragma once
#include "imgui.h"
#ifndef IMGUI_DISABLE
#include "nvn.h"

static constexpr int ImGui_ImplNvn_MaxAreas = 64;

// these return what went wrong, or NULL
IMGUI_IMPL_API const char*  ImGui_ImplNvn_Init(NvnDevice* device, NvnGetProcAddress get_function);
// also after ImGui_ImplNvn_Init failed. call it before the game ends its device
IMGUI_IMPL_API void         ImGui_ImplNvn_Shutdown();
// the picture that the game shows next. hdr_nits is for white, 0 without hdr
IMGUI_IMPL_API const char*  ImGui_ImplNvn_SetTarget(const NvnWindow* window, const NvnTexture* picture, int hdr_nits);

// of our picture. it's scaled to the game's, which can be larger
IMGUI_IMPL_API ImVec2       ImGui_ImplNvn_GetSize();
// nothing was drawn since it was made. games can change theirs
IMGUI_IMPL_API bool         ImGui_ImplNvn_IsEmpty();

// the gpu may still be reading what was drawn last
IMGUI_IMPL_API bool         ImGui_ImplNvn_CanDraw();
// areas are the parts that get shown, as x0, y0, x1, y1. imgui has to be set up as in Ui_Init
IMGUI_IMPL_API void         ImGui_ImplNvn_RenderDrawData(const ImDrawData* draw_data, const ImVec4* areas, int count);
// call it for each of the game's pictures, and always after ImGui_ImplNvn_RenderDrawData
IMGUI_IMPL_API void         ImGui_ImplNvn_Show(NvnQueue* queue);

#endif
