#include "menu_fade.h"
#include "../plugin/heap.h"
#include "strips.h"
#include <atomic>
#include <stdlib.h>
#include <string.h>
#include <utility>

// the page is gone after a moment, but until then imgui can need some, and so can the other thread
static constexpr size_t SpareSize = ImGuiOpenSize + 0x40000;

static FadePage*         g_Page; // that is drawn
static std::atomic<bool> g_HasFailed;

static void KeepRow(ScreenStrip& strip, int x0, int y0, int x1, int y1)
{
    const u32* const pixels = strip.Pixels + (size_t)(y0 % ScreenStripHeight) * ScreenWidth;
    const size_t size = Raster_GetKeptSize(pixels, ScreenWidth, x0, x1, y1 - y0);
    auto* const row = Heap_HasRoom(size + SpareSize) ? (RasterLayer::Row*)malloc(size) : nullptr;
    if (row != nullptr)
        Raster_Keep(pixels, ScreenWidth, x0, x1, y1 - y0, row);
    else
        g_HasFailed = true;
    g_Page->Rows[y0 / RasterTileSize] = row;
}

bool FadePage::Draw(const RasterTarget& target, const RasterScene& scene, ScreenStrip* strips)
{
    static RasterContent content; // too large for the stack
    Raster_GetContent(target, scene, &content);
    RasterChanges changes = {};
    bool has_changes = false;
    for (int y = 0; y < IM_COUNTOF(Rows); y++)
    {
        const uint64_t (&tiles)[IM_COUNTOF(content.Tiles[0])] = content.Tiles[y];
        if (memcmp(tiles, Content.Tiles[y], sizeof(tiles)) == 0)
            continue;
        free(std::exchange(Rows[y], nullptr));
        // all of the row, because its memory is in one part
        int first = 0, end = IM_COUNTOF(tiles);
        while (first < end && tiles[first] == 0)
            first++;
        while (first < end && tiles[end - 1] == 0)
            end--;
        changes.X0[y] = first * RasterTileSize;
        changes.X1[y] = end * RasterTileSize;
        has_changes |= first < end;
    }
    Content = content;
    IsDrawn = true;
    g_Page = this;
    g_HasFailed = false;
    if (has_changes)
        Strips_Draw(target, scene, changes, strips, KeepRow);
    if (g_HasFailed)
        Clear();
    return !g_HasFailed;
}

void FadePage::Clear()
{
    for (Row* row : Rows)
        free(row);
    *this = {};
}
