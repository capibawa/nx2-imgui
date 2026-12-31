// what imgui drew, as one block of memory:
// header, commands, vertices, indices, and for each new or changed texture a PictureTexture and its pixels.
// with a hud and a menu, there is a byte for each command after all that, 1 if it's from the menu. overlays that don't know
// it ignore it, and the pictures of older plugins just end before it
#pragma once
#include "imgui.h"
#include <stddef.h>
#include <stdint.h>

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
    int32_t  X, Y, W, H;    // the part that changed. new images come in more than one
};

// ids with this are images, with red, green, blue and alpha. other textures only have alpha
static constexpr uint32_t PictureImageBit = 1u << 31;
static constexpr int      PictureMaxImages = 32;
static constexpr size_t   PictureMaxImageSize = 0x100000, PictureMaxImagesSize = 0x200000; // of one, and of all together
static constexpr size_t   PictureImageSpace = 0x10000; // that a picture should have for new images, or they could take forever
static constexpr int Picture_GetPixelSize(uint32_t id) { return id & PictureImageBit ? 4 : 1; }

static_assert(sizeof(ImDrawVert) == 20 && sizeof(ImDrawIdx) == 2, "imgui's vertex and index formats can't be changed");

static constexpr size_t Picture_Align(size_t size) { return (size + 3) & ~(size_t)3; }

// what is drawn after it gets a command of its own. imgui only keeps a new one apart if there is a callback in between
void Picture_Split(ImDrawList* list);

// call it after the hud was drawn, if a menu follows in the same picture. so the overlay can fade only the menu
void Picture_EndHud();

// call them after ImGui::Render(). new images only fill what the rest leaves of the capacity, and go on in the next picture.
// they are shown once all of them was sent
size_t Picture_GetSize(size_t capacity);
// returns the size, or 0 if the rest doesn't fit. has_more_images if another one gets further with them
size_t Picture_Write(void* out, size_t capacity, bool* has_more_images = nullptr);

// the overlay had no memory for this one
void Picture_SendAgain(uint32_t image_id);

// instead of a whole one while nothing is shown, so that destroyed images don't stay in the overlay's memory. returns the
// size, or 0 if there are none. it always fits
size_t Picture_WriteDestroyed(void* out);

// after a break in the connection, so that the next picture has all textures again
void Picture_ResetTextures();
