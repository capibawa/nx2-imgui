// draws imgui's triangles with the cpu. the ui is always 1280x720
#pragma once
#include "imgui.h"
#include <stdint.h>

static constexpr int RasterMaxWidth = 1920, RasterMaxHeight = 1088;
static constexpr int RasterTileSize = 32;

struct RasterTarget
{
    uint32_t* Pixels; // rgba8, alpha not premultiplied
    int       Width, Height;
    int       Stride; // in pixels
};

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
    uint64_t       Id; // never used twice
    int            Width, Height;
    unsigned char* Pixels; // only alpha
};

// triangles that share a texture and a clip rect
struct RasterBatch
{
    ImVec4               ClipRect;
    const RasterTexture* Tex;
    const ImDrawVert*    Vtx;
    const ImDrawIdx*     Idx;
    int                  IdxCount;
};

// from back to front
struct RasterScene
{
    const RasterBatch* Batches;
    int                Count;
};

void Raster_GetContent(const RasterTarget& target, const RasterScene& scene, RasterContent* out);

RasterChanges Raster_FindChanges(const RasterTarget& target, const RasterContent& a, const RasterContent& b);

// only draws the tiles that are different
RasterChanges Raster_Draw(const RasterTarget& target, const RasterScene& scene, const RasterContent& old_content, const RasterContent& new_content);
