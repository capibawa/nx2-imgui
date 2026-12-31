#include "menu_fade.h"
#include "../plugin/heap.h"

struct VertexRange
{
    ImDrawIdx First, Last;
    int GetCount() const { return Last - First + 1; }
};

// commands can share their vertices, so each one only gets those that it needs
static VertexRange FindVertices(const RasterBatch& batch)
{
    const auto [first, last] = std::minmax_element(batch.Idx, batch.Idx + batch.IdxCount);
    return { *first, *last };
}

bool LeftMenu::Take(const RasterBatch* batches, int count, float opacity)
{
    Clear();
    size_t vtx_count = 0, idx_count = 0;
    for (const RasterBatch* batch = batches; batch < batches + count; batch++)
    {
        vtx_count += FindVertices(*batch).GetCount();
        idx_count += batch->IdxCount;
    }
    const size_t size = vtx_count * sizeof(ImDrawVert) + idx_count * sizeof(ImDrawIdx) + count * sizeof(RasterBatch);
    // it's gone after a moment, but until then a plugin or imgui can need some too
    if (count == 0 || !Heap_HasRoom(size + ImGuiOpenSize))
        return false;
    Vtx.reserve(vtx_count);
    Idx.reserve(idx_count);
    Batches.assign(batches, batches + count);
    for (RasterBatch& batch : Batches)
    {
        const VertexRange range = FindVertices(batch);
        const ImDrawVert* const vtx = Vtx.data() + Vtx.size();
        const ImDrawIdx* const idx = Idx.data() + Idx.size();
        Vtx.insert(Vtx.end(), batch.Vtx + range.First, batch.Vtx + range.Last + 1);
        for (int i = 0; i < batch.IdxCount; i++)
            Idx.push_back(batch.Idx[i] - range.First);
        batch.Vtx = vtx;
        batch.Idx = idx;
    }
    Time = {};
    Opacity = opacity;
    return true;
}

// gives the memory back too
void LeftMenu::Clear() { *this = {}; }
