// how see-through the menu is while it opens, closes or changes to another page
#pragma once
#include "../common/raster.h"
#include "screen.h"

// short enough that nobody has to wait for it
static constexpr float MenuFadeMs = 160;

struct FadeTime
{
    float Progress = 0; // 1 when it's done

    void Step(float ms) { Progress = std::min(Progress + ms / MenuFadeMs, 1.0f); }
    bool IsDone() const { return Progress >= 1; }
    // how much of the new one is there, the rest is still what was left. most of it happens at the start
    float GetIn() const { return 1 - (1 - Progress) * (1 - Progress); }
    float GetOut() const { return 1 - GetIn(); }
};

// a page of the menu while it fades. drawing two of them again and again would take too long
struct FadePage : RasterLayer
{
    float Opacity; // that it had when it started to leave

    // only what changed. false if there is not enough memory, then it's empty. all batches have to be solid
    bool Draw(const RasterTarget& target, const RasterScene& scene, ScreenStrip* strips);
    void Clear();
    bool IsEmpty() const { return !IsDrawn; }

private:
    bool IsDrawn;
};
