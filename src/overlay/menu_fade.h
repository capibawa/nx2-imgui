// how see-through the menu is while it opens, closes or changes to another page
#pragma once
#include "../common/raster.h"
#include <vector>

// short enough that nobody has to wait for it
static constexpr float MenuFadeMs = 130;

struct FadeTime
{
    float Progress = 0; // 1 when it's done

    void Step(float ms) { Progress = std::min(Progress + ms / MenuFadeMs, 1.0f); }
    bool IsDone() const { return Progress >= 1; }
    // most of it happens at the start, and while one page replaces another the game hardly shows through both
    float GetIn() const { return 1 - (1 - Progress) * (1 - Progress); }
    float GetOut() const { return 1 - Progress * Progress; }
};

// what was in the place of the menu until now. a plugin or imgui only have the last picture, so this has its own copy
struct LeftMenu
{
    // false if there is not enough memory. the textures aren't copied
    bool  Take(const RasterBatch* batches, int count, float opacity);
    void  Clear();
    bool  IsEmpty() const { return Batches.empty(); }
    float GetOpacity() const { return Opacity * Time.GetOut(); }

    std::vector<RasterBatch> Batches;
    FadeTime                 Time;

private:
    std::vector<ImDrawVert> Vtx;
    std::vector<ImDrawIdx>  Idx;
    float                   Opacity; // when it was left
};
