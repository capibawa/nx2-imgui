// dear imgui renderer backend for drako3d (switch 2)
// use it with a platform backend like imgui_impl_ounce

#pragma once
#include "imgui.h"
#ifndef IMGUI_DISABLE
#include <drako3d.h>

struct ImGui_ImplDrako3d_InitInfo
{
    DkDevice    Device;
    DkQueue     Queue;          // graphics queue the commands get submitted to
    uint32_t    FramesInFlight; // at least 2
    uint32_t    MaxTextures;    // including font atlases. 0: 64
};

IMGUI_IMPL_API bool         ImGui_ImplDrako3d_Init(const ImGui_ImplDrako3d_InitInfo* info);
IMGUI_IMPL_API void         ImGui_ImplDrako3d_Shutdown();
IMGUI_IMPL_API void         ImGui_ImplDrako3d_NewFrame();

// needs a bound render target. submit the commands and flush or present before calling it again.
// overwrites 3d state. if you bind your own descriptor sets afterwards, add a DkInvalidateFlags_Descriptors barrier
IMGUI_IMPL_API void         ImGui_ImplDrako3d_RenderDrawData(ImDrawData* draw_data, DkCmdBuf cmdbuf);

// remove a texture after submitting the last frame that uses it, and keep its memory until the gpu is done.
// a removed texture counts towards MaxTextures for FramesInFlight more frames
IMGUI_IMPL_API ImTextureID  ImGui_ImplDrako3d_AddTexture(const DkImageView* view);
IMGUI_IMPL_API void         ImGui_ImplDrako3d_RemoveTexture(ImTextureID tex_id);

// for draw callbacks, in GetPlatformIO().Renderer_RenderState
struct ImGui_ImplDrako3d_RenderState
{
    DkCmdBuf    CmdBuf;
    uint32_t    SamplerId; // 0: linear, 1: nearest
};

#endif
