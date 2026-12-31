// draws imgui's triangles with the cpu. the ui is always 1280x720
#pragma once
#include "imgui.h"
#include <algorithm>
#include <atomic>
#include <math.h>
#include <stdint.h>

static constexpr int RasterMaxWidth = 1920, RasterMaxHeight = 1088;
static constexpr int RasterTileSize = 32;
static constexpr int RasterMaxTextureSize = 1024;

struct RasterTarget
{
    int Width, Height;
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
    unsigned char* Pixels;
    bool           IsImage; // 4 bytes per pixel, red, green, blue and alpha. otherwise only alpha
};

// a finished picture, so that what is in it doesn't have to be drawn again while it fades. large parts of a menu have one
// color, and take almost no memory this way
struct RasterLayer
{
    static constexpr int BlockWidth = 16, BlockHeight = 8;
    using Line = uint32_t[BlockWidth];
    struct Block
    {
        uint32_t Color;
        uint16_t First; // of its lines, from 1. 0 if all of it has this color
        uint16_t Step;  // to the next line. 0 if all are the same, like next to a window
    };
    struct Row // of tiles. the lines come right after it
    {
        Block Blocks[RasterTileSize / BlockHeight][RasterMaxWidth / BlockWidth];
    };
    RasterContent Content;
    Row*          Rows[RasterMaxHeight / RasterTileSize]; // null for nothing
};

// one picture takes the place of another one. their opacities add up, so nothing shows through where both are solid.
// either can be null
struct RasterFade
{
    const RasterLayer* From;
    const RasterLayer* To;
    uint8_t            FromOpacity, ToOpacity;
};

// triangles that share a texture and a clip rect
struct RasterBatch
{
    ImVec4            ClipRect;
    RasterTexture     Tex;
    const ImDrawVert* Vtx;
    const ImDrawIdx*  Idx;
    int               IdxCount;
    // those next to each other with the same layer become see-through together, as if they were one picture. otherwise what a
    // window covers would show through it. 255 for solid, then the layer doesn't matter
    uint8_t           Opacity = 255, Layer = 0;
    const RasterFade* Fade = nullptr; // is drawn instead of triangles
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

RasterChanges Raster_FindChanges(const RasterTarget& target, const RasterContent& a, const RasterContent& b);

// only draws what changed in the rows from y0 to y1. pixels starts with row y0, and is rgba8 with alpha not premultiplied.
// layer is for one that isn't solid, as wide as the target and RasterTileSize high. without it, all of them are
void Raster_DrawStrip(const RasterTarget& target, const RasterScene& scene, const RasterChanges& changes, uint32_t* pixels, uint32_t* layer, int y0, int y1);

// for a row of tiles of a RasterLayer: how much memory it needs, and copies it there. pixels starts with the row, and x0 and
// x1 are multiples of RasterTileSize
size_t Raster_GetKeptSize(const uint32_t* pixels, int width, int x0, int x1, int height);
void   Raster_Keep(const uint32_t* pixels, int width, int x0, int x1, int height, RasterLayer::Row* out);

// the whole picture has 8 MB, so it's drawn in strips, one after another into the same pixels. strip_height is a multiple
// of RasterTileSize. copy gets x0, y0, x1, y1 of the changes in each row of tiles. several threads can share the work, with
// the same next_strip, which starts at 0, and pixels and a layer of their own
template <typename F>
void Raster_Draw(const RasterTarget& target, const RasterScene& scene, const RasterChanges& changes, uint32_t* pixels, uint32_t* layer, int strip_height,
                 std::atomic<int>& next_strip, F&& copy)
{
    for (int strip; (strip = next_strip++ * strip_height) < target.Height;)
    {
        const int end = std::min(strip + strip_height, target.Height);
        bool is_drawn = false;
        for (int y = strip; y < end; y += RasterTileSize)
        {
            const int tile = y / RasterTileSize;
            if (changes.X0[tile] >= changes.X1[tile])
                continue;
            if (!is_drawn)
                Raster_DrawStrip(target, scene, changes, pixels, layer, strip, end);
            is_drawn = true;
            copy(changes.X0[tile], y, changes.X1[tile], std::min(y + RasterTileSize, end));
        }
    }
}
