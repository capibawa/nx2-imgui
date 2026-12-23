#include "plugin_picture.h"
#include "imgui_internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static constexpr float MaxArea = 32.0f * 1280 * 720; // or drawing it could take seconds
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
    if (size < sizeof(PictureHeader))
        return "its picture is too small";
    if (size > Capacity)
    {
        if (!Reserve(&Data, size))
            return NoMemory;
        Capacity = size;
    }
    memcpy(Data, picture, size);

    PictureHeader header;
    memcpy(&header, Data, sizeof(header));
    const uint64_t cmd_at = sizeof(header);
    const uint64_t vtx_at = cmd_at + (uint64_t)header.CmdCount * sizeof(PictureCmd);
    const uint64_t idx_at = vtx_at + (uint64_t)header.VtxCount * sizeof(ImDrawVert);
    const uint64_t textures_at = idx_at + Picture_Align((size_t)header.IdxCount * sizeof(ImDrawIdx));
    if (textures_at > size)
        return "its picture is cut off";
    if (const char* error = ReadTextures(Data + textures_at, Data + size, header.TextureCount))
        return error;
    return ReadCommands((const PictureCmd*)(Data + cmd_at), (const ImDrawVert*)(Data + vtx_at), (const ImDrawIdx*)(Data + idx_at), header);
}

PluginPicture::Texture* PluginPicture::FindTexture(uint32_t plugin_id)
{
    for (Texture& tex : Textures)
        if (tex.PluginId == plugin_id)
            return &tex;
    return nullptr;
}

const char* PluginPicture::ReadTextures(const char* p, const char* end, uint32_t count)
{
    static constexpr char broken[] = "it has a broken texture";
    static uint64_t last_id;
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
        if (change.Width < 2 || change.Width > PictureMaxTextureSize || change.Height < 2 || change.Height > PictureMaxTextureSize ||
            !is_inside(change.X, change.W, change.Width) || !is_inside(change.Y, change.H, change.Height) ||
            (size_t)(end - p) < Picture_Align((size_t)change.W * change.H))
            return broken;
        if (tex == nullptr)
        {
            tex = FindTexture(0);
            if (tex == nullptr)
                return "it has too many textures";
            tex->Raster = { ++last_id, change.Width, change.Height, (unsigned char*)calloc(change.Width, change.Height) };
            if (tex->Raster.Pixels == nullptr)
                return NoMemory;
            tex->PluginId = change.Id;
        }
        else if (tex->Raster.Width != change.Width || tex->Raster.Height != change.Height)
            return broken;
        for (int y = 0; y < change.H; y++)
            memcpy(tex->Raster.Pixels + (size_t)(change.Y + y) * change.Width + change.X, p + (size_t)y * change.W, change.W);
        p += Picture_Align((size_t)change.W * change.H);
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
    const auto is_uv = [](float v) { return v >= 0.0f && v <= 1.0f; };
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
        // plugins can't have textures of their own
        const Texture* tex = cmd->Texture != 0 ? FindTexture(cmd->Texture) : nullptr;
        if (tex != nullptr)
            Batches[count++] = { cmd->ClipRect, &tex->Raster, vtx + cmd->VtxOffset, idx + cmd->IdxOffset, (int)cmd->ElemCount };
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
