// what imgui drew, as one block of memory:
// header, commands, vertices, indices, and for each new or changed texture a PictureTexture and its pixels
#pragma once
#include "imgui.h"
#include <stddef.h>
#include <stdint.h>

static constexpr int PictureMaxTextureSize = 1024;

struct PictureHeader
{
    uint32_t CmdCount, VtxCount, IdxCount, TextureCount;
};

struct PictureCmd
{
    ImVec4   ClipRect;
    uint32_t Texture;
    uint32_t VtxOffset, IdxOffset, ElemCount;
};

struct PictureTexture
{
    uint32_t Id;
    int32_t  Width, Height; // 0 if it's gone
    int32_t  X, Y, W, H;    // the part that changed. one byte per pixel
};

static_assert(sizeof(ImDrawVert) == 20 && sizeof(ImDrawIdx) == 2, "imgui's vertex and index formats can't be changed");

static constexpr size_t Picture_Align(size_t size) { return (size + 3) & ~(size_t)3; }

// call after ImGui::Render(). returns the size, or 0 if it doesn't fit
size_t Picture_Write(void* out, size_t capacity);

// after a break in the connection, so that the next picture has all textures again
void Picture_ResetTextures();
