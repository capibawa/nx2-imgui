// draws imgui with the cpu
#pragma once
#include "imgui.h"
#include <stdint.h>

static constexpr int RasterMaxWidth = 1280, RasterMaxHeight = 1088;
static constexpr int RasterTileSize = 32;

struct RasterTarget
{
    uint32_t* Pixels; // rgba8, alpha not premultiplied
    int       Width, Height;
    int       Stride;  // in pixels
    bool      Rotated; // handheld: x goes down the screen, y goes from right to left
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

// call after ImGui::Render(). io.Fonts->TexDesiredFormat has to be ImTextureFormat_Alpha8
void Raster_UpdateTextures();

void Raster_GetContent(const RasterTarget& target, const ImDrawData* draw_data, RasterContent* out);

// only draws the tiles that are different
RasterChanges Raster_Draw(const RasterTarget& target, const ImDrawData* draw_data, const RasterContent& old_content, const RasterContent& new_content);
