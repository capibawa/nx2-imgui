// draws imgui's triangles with the cpu. the ui is always 1280x720
#pragma once
#include "imgui.h"
#include <algorithm>
#include <math.h>
#include <stdint.h>

static constexpr int RasterMaxWidth = 1920, RasterMaxHeight = 1088;
static constexpr int RasterTileSize = 32;
static constexpr int RasterMaxTextureSize = 1024;

struct RasterTarget
{
    uint32_t* Pixels; // rgba8, alpha not premultiplied
    int       Width, Height;
};

// ---- what a gpu that draws imgui's triangles needs too

// pixels are drawn if their center is inside
inline int Raster_GetFirstPixel(float edge) { return (int)ceilf(edge - 0.5f); }

// if the next two triangles are an upright rect in one color, like boxes and letters.
// vtx[idx[0]], [1], [2] and [5] are its corners, 0 and 2 are opposite ones
bool Raster_IsRect(const ImDrawVert* vtx, const ImDrawIdx* idx, int idx_count);

// imgui's text has the size of the screen's pixels but can be half a pixel off, which would blur it. this is how far to
// move such a rect. it takes opposite corners, in pixels of the target and of the texture
ImVec2 Raster_GetMoveToPixels(ImVec2 pos, ImVec2 end, ImVec2 uv, ImVec2 uv_end);

// ---- what the cpu draws

// a hash of what is in each tile, 0 for nothing
struct RasterContent
{
    uint64_t Tiles[RasterMaxHeight / RasterTileSize][RasterMaxWidth / RasterTileSize];
    bool operator==(const RasterContent&) const = default;
};

// the changed pixels of each row of tiles
struct RasterChanges
{
    int X0[RasterMaxHeight / RasterTileSize], X1[RasterMaxHeight / RasterTileSize];
};

struct RasterTexture
{
    uint64_t       Id; // from Raster_NewTextureId
    int            Width, Height;
    unsigned char* Pixels; // only alpha
};

// triangles that share a texture and a clip rect
struct RasterBatch
{
    ImVec4            ClipRect;
    RasterTexture     Tex;
    const ImDrawVert* Vtx;
    const ImDrawIdx*  Idx;
    int               IdxCount;
};

// from back to front
struct RasterScene
{
    const RasterBatch* Batches;
    int                Count;
};

// never the same one twice, or changes would be missed
uint64_t Raster_NewTextureId();
// what imgui drew, for code that runs imgui itself. it also takes care of imgui's textures, so call it once after each
// ImGui::Render(). valid until ImGui::NewFrame()
RasterScene Raster_GetScene(const ImDrawData* draw_data);

void Raster_GetContent(const RasterTarget& target, const RasterScene& scene, RasterContent* out);

// copy gets x0, y0, x1, y1 of the changes in each row of tiles
template <typename F> void Raster_ForEachChange(const RasterTarget& target, const RasterChanges& changes, F&& copy)
{
    for (int y = 0; y < target.Height; y += RasterTileSize)
        if (const int tile = y / RasterTileSize; changes.X0[tile] < changes.X1[tile])
            copy(changes.X0[tile], y, changes.X1[tile], std::min(y + RasterTileSize, target.Height));
}

RasterChanges Raster_FindChanges(const RasterTarget& target, const RasterContent& a, const RasterContent& b);

// only draws the tiles that are different
RasterChanges Raster_Draw(const RasterTarget& target, const RasterScene& scene, const RasterContent& old_content, const RasterContent& new_content);
