#include "plugin_picture.h"
#include "../plugin/heap.h"
#include "imgui_internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static constexpr float MaxArea = 32.0f * 1280 * 720; // or drawing it could take seconds
// images don't get this, or there would be none left for a large picture, or for imgui here
static constexpr size_t MemoryWithoutImages = 0x200000 + ImGuiOpenSize;
static constexpr char NoMemory[] = "there is no memory left for its picture";

template <typename T>
static bool Reserve(T** data, size_t bytes)
{
    void* grown = realloc(*data, bytes);
    if (grown == nullptr)
        return false;
    *data = (T*)grown;
    return true;
}

const char* PluginPicture::Read(const void* picture, size_t size)
{
    BatchCount = 0;
    Marks = nullptr;
    if (size < sizeof(PictureHeader))
        return "its picture is too small";
    if (size > Capacity)
    {
        if (!Reserve(&Data, size))
            return NoMemory;
        Capacity = size;
    }
    memcpy(Data, picture, size);
    Size = size;

    PictureHeader header;
    memcpy(&header, Data, sizeof(header));
    const uint64_t cmd_at = sizeof(header);
    const uint64_t vtx_at = cmd_at + (uint64_t)header.CmdCount * sizeof(PictureCmd);
    const uint64_t idx_at = vtx_at + (uint64_t)header.VtxCount * sizeof(ImDrawVert);
    const uint64_t textures_at = idx_at + Picture_Align((size_t)header.IdxCount * sizeof(ImDrawIdx));
    if (textures_at > size)
        return "its picture is cut off";
    const char* p = Data + textures_at;
    if (const char* error = ReadTextures(p, Data + size, header.TextureCount))
        return error;
    if (header.CmdCount != 0 && (size_t)(Data + size - p) >= header.CmdCount)
        Marks = p;
    return ReadCommands((const PictureCmd*)(Data + cmd_at), (const ImDrawVert*)(Data + vtx_at), (const ImDrawIdx*)(Data + idx_at), header);
}

PluginPicture::Texture* PluginPicture::FindTexture(uint32_t plugin_id)
{
    for (Texture& tex : Textures)
        if (tex.PluginId == plugin_id)
            return &tex;
    return nullptr;
}

bool PluginPicture::HasTexture(const RasterTexture& texture) const
{
    for (const Texture& tex : Textures)
        if (tex.PluginId != 0 && tex.Raster.Id == texture.Id && tex.Raster.Pixels == texture.Pixels)
            return true;
    return false;
}

bool PluginPicture::MissesImage() const
{
    for (const Texture& tex : Textures)
        if (tex.PluginId != 0 && tex.Raster.Pixels == nullptr)
            return true;
    return false;
}

static size_t SizeOf(uint32_t plugin_id, int width, int height) { return (size_t)width * height * Picture_GetPixelSize(plugin_id); }

static unsigned char* AllocateImage(size_t size)
{
    if (!Heap_HasRoom(size + MemoryWithoutImages))
        return nullptr;
    void* pixels = calloc(size, 1);
    // a picture needs it in one part. volatile, or the compiler leaves this out
    void* volatile rest = malloc(MemoryWithoutImages);
    if (rest == nullptr)
    {
        free(pixels);
        return nullptr;
    }
    free(rest);
    return (unsigned char*)pixels;
}

uint32_t PluginPicture::FindMemoryForImage()
{
    for (Texture& tex : Textures)
    {
        if (tex.PluginId == 0 || tex.Raster.Pixels != nullptr)
            continue;
        tex.Raster.Pixels = AllocateImage(SizeOf(tex.PluginId, tex.Raster.Width, tex.Raster.Height));
        if (tex.Raster.Pixels == nullptr)
            continue;
        // the next picture can be the same as the last one, but has to be read
        Size = 0;
        return tex.PluginId;
    }
    return 0;
}

size_t PluginPicture::GetTexturesSize() const
{
    size_t size = 0;
    for (const Texture& tex : Textures)
        size += SizeOf(tex.PluginId, tex.Raster.Width, tex.Raster.Height);
    return size;
}

const char* PluginPicture::ReadTextures(const char*& p, const char* end, uint32_t count)
{
    static constexpr char broken[] = "it has a broken texture";
    for (uint32_t i = 0; i < count; i++)
    {
        PictureTexture change;
        if ((size_t)(end - p) < sizeof(change))
            return broken;
        memcpy(&change, p, sizeof(change));
        p += sizeof(change);
        if (change.Id == 0)
            return broken;
        Texture* tex = FindTexture(change.Id);
        if (change.Width == 0)
        {
            if (tex != nullptr)
            {
                free(tex->Raster.Pixels);
                *tex = {};
            }
            continue;
        }

        const auto is_inside = [](int32_t start, int32_t length, int32_t size) { return start >= 0 && length >= 0 && start <= size && length <= size - start; };
        // drawing reads two pixels in each direction
        if (change.Width < 2 || change.Width > RasterMaxTextureSize || change.Height < 2 || change.Height > RasterMaxTextureSize ||
            !is_inside(change.X, change.W, change.Width) || !is_inside(change.Y, change.H, change.Height) ||
            (size_t)(end - p) < Picture_Align(SizeOf(change.Id, change.W, change.H)))
            return broken;
        if (tex == nullptr)
        {
            tex = FindTexture(0);
            const size_t size = SizeOf(change.Id, change.Width, change.Height);
            if (tex == nullptr || GetTexturesSize() + size > MaxTexturesSize)
                return "it has too many textures";
            const bool is_image = (change.Id & PictureImageBit) != 0;
            unsigned char* pixels = is_image ? AllocateImage(size) : (unsigned char*)calloc(size, 1);
            if (pixels == nullptr && !is_image)
                return NoMemory;
            tex->Raster = { Raster_NewTextureId(), change.Width, change.Height, pixels, is_image };
            tex->PluginId = change.Id;
        }
        else if (tex->Raster.Width != change.Width || tex->Raster.Height != change.Height)
            return broken;
        for (int y = 0; y < change.H && tex->Raster.Pixels != nullptr; y++)
            memcpy(tex->Raster.Pixels + SizeOf(change.Id, change.Width, change.Y + y) + SizeOf(change.Id, change.X, 1), p + SizeOf(change.Id, change.W, y), SizeOf(change.Id, change.W, 1));
        p += Picture_Align(SizeOf(change.Id, change.W, change.H));
    }
    return nullptr;
}

// at most how many pixels a triangle covers
static float AreaOf(const ImVec4& clip, const ImDrawVert& a, const ImDrawVert& b, const ImDrawVert& c)
{
    const auto length = [](float a, float b, float c, float from, float to)
    {
        const float length = ImMin(ImMax(ImMax(a, b), c), to) - ImMax(ImMin(ImMin(a, b), c), from);
        return ImMax(length, 0.0f);
    };
    return length(a.pos.x, b.pos.x, c.pos.x, ImMax(clip.x, 0.0f), ImMin(clip.z, 1280.0f)) *
           length(a.pos.y, b.pos.y, c.pos.y, ImMax(clip.y, 0.0f), ImMin(clip.w, 720.0f)) / 2;
}

const char* PluginPicture::ReadCommands(const PictureCmd* cmds, const ImDrawVert* vtx, const ImDrawIdx* idx, const PictureHeader& header)
{
    static constexpr char broken[] = "it has broken triangles";
    // drawing stays inside of the texture. much larger ones don't fit into its numbers
    const auto is_uv = [](float v) { return v >= -4.0f && v <= 4.0f; };
    for (uint32_t i = 0; i < header.VtxCount; i++)
        if (!is_uv(vtx[i].uv.x) || !is_uv(vtx[i].uv.y) || !isfinite(vtx[i].pos.x) || !isfinite(vtx[i].pos.y))
            return broken;
    if ((int)header.CmdCount > BatchCapacity)
    {
        if (!Reserve(&Batches, header.CmdCount * sizeof(RasterBatch)))
            return NoMemory;
        BatchCapacity = (int)header.CmdCount;
    }
    int count = 0;
    uint32_t idx_left = header.IdxCount; // each one is only used once
    float area = 0.0f;
    for (const PictureCmd* cmd = cmds; cmd < cmds + header.CmdCount; cmd++)
    {
        if (cmd->ElemCount == 0)
            continue;
        if (cmd->VtxOffset >= header.VtxCount || cmd->IdxOffset > header.IdxCount || cmd->ElemCount > header.IdxCount - cmd->IdxOffset ||
            cmd->ElemCount > idx_left || cmd->ElemCount % 3 != 0)
            return broken;
        idx_left -= cmd->ElemCount;
        ImDrawIdx last = 0;
        for (const ImDrawIdx* p = idx + cmd->IdxOffset; p < idx + cmd->IdxOffset + cmd->ElemCount; p++)
            last = *p > last ? *p : last;
        if (last >= header.VtxCount - cmd->VtxOffset)
            return broken;
        for (uint32_t i = 0; i < cmd->ElemCount && area <= MaxArea; i += 3)
        {
            const ImDrawIdx* p = idx + cmd->IdxOffset + i;
            const ImDrawVert* v = vtx + cmd->VtxOffset;
            area += AreaOf(cmd->ClipRect, v[p[0]], v[p[1]], v[p[2]]);
        }
        if (area > MaxArea)
            return "it draws too much on top of each other";
        // there can be no memory for an image, or not all of it is here yet
        const Texture* tex = cmd->Texture != 0 ? FindTexture(cmd->Texture) : nullptr;
        if (tex != nullptr && tex->Raster.Pixels != nullptr)
            Batches[count++] = { cmd->ClipRect, tex->Raster, vtx + cmd->VtxOffset, idx + cmd->IdxOffset, (int)cmd->ElemCount, 255,
                                 Marks != nullptr && Marks[cmd - cmds] != 0 ? PictureLayer_Menu : PictureLayer_Hud };
    }
    BatchCount = count;
    return nullptr;
}

void PluginPicture::Clear()
{
    for (Texture& tex : Textures)
        free(tex.Raster.Pixels);
    free(Data);
    free(Batches);
    *this = {};
}
