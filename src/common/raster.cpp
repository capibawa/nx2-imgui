#define IMGUI_DEFINE_MATH_OPERATORS
#include "raster.h"
#include "imgui_internal.h"
#include <string.h>
#include <utility>

uint64_t Raster_NewTextureId()
{
    static uint64_t last;
    return ++last;
}

static void UpdateTexture(ImTextureData* tex)
{
    if (tex->Status == ImTextureStatus_WantDestroy && tex->UnusedFrames > 0)
    {
        tex->SetTexID(ImTextureID_Invalid);
        tex->SetStatus(ImTextureStatus_Destroyed);
        return;
    }
    if (tex->Status == ImTextureStatus_WantCreate)
        tex->SetTexID(Raster_NewTextureId());
    if (tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates)
        tex->SetStatus(ImTextureStatus_OK);
}

RasterScene Raster_GetScene(const ImDrawData* draw_data)
{
    static ImVector<RasterBatch> batches;
    for (ImTextureData* tex : *draw_data->Textures)
        UpdateTexture(tex);
    batches.resize(0);
    for (const ImDrawList* list : draw_data->CmdLists)
        for (const ImDrawCmd& cmd : list->CmdBuffer)
            // textures that aren't imgui's can't be drawn
            if (const ImTextureData* tex = cmd.TexRef._TexData; tex != nullptr && cmd.UserCallback == nullptr && cmd.ElemCount > 0)
                batches.push_back({ cmd.ClipRect, { tex->TexID, tex->Width, tex->Height, tex->Pixels, tex->Format == ImTextureFormat_RGBA32 },
                                    list->VtxBuffer.Data + cmd.VtxOffset, list->IdxBuffer.Data + cmd.IdxOffset, (int)cmd.ElemCount });
    return { batches.Data, batches.Size };
}

// ---- triangles

struct IntRect
{
    int X0, Y0, X1, Y1;
    bool IsEmpty() const { return X0 >= X1 || Y0 >= Y1; }
};

struct Point
{
    ImVec2 Pos; // in pixels of the target
    ImVec2 Uv;  // in pixels of the texture
    ImU32  Col;
};

struct Primitive
{
    bool                 IsRect; // upright and in one color, like boxes and glyphs. P[0] and P[2] are opposite corners
    Point                P[4];   // a triangle has 3
    const RasterBatch*   Batch;
    const RasterTexture* Tex;    // of the batch
    IntRect              Clip;
    IntRect              Bounds; // the pixels it can touch
};

static IntRect PixelsBetween(ImVec2 a, ImVec2 b)
{
    return { Raster_GetFirstPixel(ImMin(a.x, b.x)), Raster_GetFirstPixel(ImMin(a.y, b.y)),
             Raster_GetFirstPixel(ImMax(a.x, b.x)), Raster_GetFirstPixel(ImMax(a.y, b.y)) };
}

static IntRect Intersect(const IntRect& a, const IntRect& b)
{
    return { ImMax(a.X0, b.X0), ImMax(a.Y0, b.Y0), ImMin(a.X1, b.X1), ImMin(a.Y1, b.Y1) };
}

bool Raster_IsRect(const ImDrawVert* vtx, const ImDrawIdx* idx, int idx_count)
{
    if (idx_count < 6 || idx[3] != idx[0] || idx[4] != idx[2])
        return false;
    const ImDrawVert& a = vtx[idx[0]], &b = vtx[idx[1]], &c = vtx[idx[2]], &d = vtx[idx[5]];
    return a.pos.y == b.pos.y && b.pos.x == c.pos.x && c.pos.y == d.pos.y && d.pos.x == a.pos.x &&
           a.uv.y == b.uv.y && b.uv.x == c.uv.x && c.uv.y == d.uv.y && d.uv.x == a.uv.x &&
           a.col == b.col && a.col == c.col && a.col == d.col;
}

static float MoveToPixel(float pos, float uv, float size, float uv_size)
{
    if (ImAbs(size - uv_size) > 0.01f)
        return 0.0f;
    // a bit more than half, so that a whole line of text goes the same way
    const float offset = pos - uv;
    return ImFloor(offset + 0.51f) - offset;
}

ImVec2 Raster_GetMoveToPixels(ImVec2 pos, ImVec2 end, ImVec2 uv, ImVec2 uv_end)
{
    const ImVec2 size = end - pos, uv_size = uv_end - uv;
    return ImVec2(MoveToPixel(pos.x, uv.x, size.x, uv_size.x), MoveToPixel(pos.y, uv.y, size.y, uv_size.y));
}

// those that can touch the rows from y0 to y1, from back to front
template <typename F, typename G>
static void ForEachPrimitive(const RasterTarget& target, const RasterScene& scene, int y0, int y1, G&& draw_fade, F&& draw)
{
    const ImVec2 scale(target.Width / 1280.0f, target.Height / 720.0f);
    // each strip goes through all of them, so most have to be skipped quickly. text can still move by a pixel
    const float min_y = (y0 - 1) / scale.y, max_y = (y1 + 1) / scale.y;

    for (const RasterBatch* batch = scene.Batches; batch < scene.Batches + scene.Count; batch++)
    {
        if (batch->Fade != nullptr)
        {
            draw_fade(*batch->Fade);
            continue;
        }
        Primitive prim;
        prim.Clip = Intersect(PixelsBetween(ImVec2(batch->ClipRect.x, batch->ClipRect.y) * scale, ImVec2(batch->ClipRect.z, batch->ClipRect.w) * scale),
                              { 0, 0, target.Width, target.Height });
        if (prim.Clip.IsEmpty() || prim.Clip.Y0 >= y1 || prim.Clip.Y1 <= y0)
            continue;
        prim.Batch = batch;
        prim.Tex = &batch->Tex;
        const ImVec2 tex_size((float)prim.Tex->Width, (float)prim.Tex->Height);
        const ImDrawIdx* idx = batch->Idx;
        const ImDrawIdx* end = idx + batch->IdxCount;
        const ImDrawVert* vtx = batch->Vtx;
        while (idx < end)
        {
            // both triangles of a rect have the same height
            const float a = vtx[idx[0]].pos.y, b = vtx[idx[1]].pos.y, c = vtx[idx[2]].pos.y;
            if ((a < min_y && b < min_y && c < min_y) || (a > max_y && b > max_y && c > max_y))
            {
                idx += 3;
                continue;
            }
            prim.IsRect = Raster_IsRect(vtx, idx, (int)(end - idx));
            const ImDrawVert* v[4] = { &vtx[idx[0]], &vtx[idx[1]], &vtx[idx[2]], prim.IsRect ? &vtx[idx[5]] : nullptr };
            const int count = prim.IsRect ? 4 : 3;
            idx += prim.IsRect ? 6 : 3;
            for (int i = 0; i < count; i++)
                prim.P[i] = { v[i]->pos * scale, v[i]->uv * tex_size, v[i]->col };
            if (prim.IsRect)
            {
                const ImVec2 move = Raster_GetMoveToPixels(prim.P[0].Pos, prim.P[2].Pos, prim.P[0].Uv, prim.P[2].Uv);
                for (Point& p : prim.P)
                    p.Pos += move;
            }
            ImVec2 min(FLT_MAX, FLT_MAX), max(-FLT_MAX, -FLT_MAX);
            for (int i = 0; i < count; i++)
            {
                min = ImMin(min, prim.P[i].Pos);
                max = ImMax(max, prim.P[i].Pos);
            }
            prim.Bounds = Intersect(prim.Clip, PixelsBetween(min, max));
            if (!prim.Bounds.IsEmpty())
                draw(prim);
        }
    }
}

// ---- what changed

static uint64_t Mix(uint64_t hash, uint64_t value)
{
    hash = (hash ^ value) * 0x9E3779B97F4A7C15;
    return hash ^ hash >> 32;
}

static uint64_t HashOf(const Primitive& prim)
{
    uint64_t hash = Mix(prim.Tex->Id, prim.IsRect);
    if (prim.Batch->Opacity != 255)
        hash = Mix(hash, (uint64_t)prim.Batch->Opacity << 8 | prim.Batch->Layer);
    hash = Mix(hash, (uint64_t)prim.Clip.X0 << 48 | (uint64_t)prim.Clip.Y0 << 32 | (uint64_t)prim.Clip.X1 << 16 | (uint64_t)prim.Clip.Y1);
    for (int i = 0; i < (prim.IsRect ? 4 : 3); i++)
    {
        uint64_t pos, uv;
        memcpy(&pos, &prim.P[i].Pos, sizeof(pos));
        memcpy(&uv, &prim.P[i].Uv, sizeof(uv));
        hash = Mix(Mix(Mix(hash, pos), uv), prim.P[i].Col);
    }
    return hash;
}

void Raster_GetContent(const RasterTarget& target, const RasterScene& scene, RasterContent* out)
{
    memset(out, 0, sizeof(*out));
    const auto add_fade = [&](const RasterFade& fade)
    {
        for (int y = 0; y < IM_COUNTOF(out->Tiles); y++)
            for (int x = 0; x < IM_COUNTOF(out->Tiles[y]); x++)
            {
                const uint64_t from = fade.From != nullptr ? fade.From->Content.Tiles[y][x] : 0, to = fade.To != nullptr ? fade.To->Content.Tiles[y][x] : 0;
                // the same as if it was drawn, so nothing has to be drawn again once the fade is over
                if (from == 0 && out->Tiles[y][x] == 0 && fade.ToOpacity == 255)
                    out->Tiles[y][x] = to;
                else if ((from | to) != 0)
                    out->Tiles[y][x] = Mix(Mix(Mix(out->Tiles[y][x], from), to), (uint64_t)fade.FromOpacity << 8 | fade.ToOpacity) | 1;
            }
    };
    ForEachPrimitive(target, scene, 0, target.Height, add_fade, [&](const Primitive& prim)
    {
        const uint64_t hash = HashOf(prim);
        for (int y = prim.Bounds.Y0 / RasterTileSize; y <= (prim.Bounds.Y1 - 1) / RasterTileSize; y++)
            for (int x = prim.Bounds.X0 / RasterTileSize; x <= (prim.Bounds.X1 - 1) / RasterTileSize; x++)
                out->Tiles[y][x] = Mix(out->Tiles[y][x], hash) | 1;
    });
}

RasterChanges Raster_FindChanges(const RasterTarget& target, const RasterContent& a, const RasterContent& b)
{
    RasterChanges changes = {};
    for (int y = 0; y * RasterTileSize < target.Height; y++)
    {
        int first = 0, end = IM_COUNTOF(a.Tiles[y]);
        while (first < end && a.Tiles[y][first] == b.Tiles[y][first])
            first++;
        while (first < end && a.Tiles[y][end - 1] == b.Tiles[y][end - 1])
            end--;
        changes.X0[y] = first * RasterTileSize;
        changes.X1[y] = ImMin(end * RasterTileSize, target.Width);
    }
    return changes;
}

// calls draw(y, x0, x1) for the changed part of each row
template <typename F>
static void ForEachChangedRow(const RasterChanges& changes, const IntRect& rect, F&& draw)
{
    for (int y = rect.Y0; y < rect.Y1;)
    {
        const int tile = y / RasterTileSize, end = ImMin(rect.Y1, (tile + 1) * RasterTileSize);
        const int x0 = ImMax(rect.X0, changes.X0[tile]), x1 = ImMin(rect.X1, changes.X1[tile]);
        if (x0 < x1)
            for (; y < end; y++)
                draw(y, x0, x1);
        y = end;
    }
}

// ---- pixels

static uint32_t Div255(uint32_t v)
{
    v += 128;
    return (v + (v >> 8)) >> 8;
}

static inline uint32_t MixRgb(uint32_t dst, ImU32 col, uint32_t weight)
{
    const uint32_t rb = (dst & 0xFF00FF) * (255 - weight) + (col & 0xFF00FF) * weight + 0x800080;
    const uint32_t g = (dst >> 8 & 0xFF) * (255 - weight) + (col >> 8 & 0xFF) * weight;
    return ((rb + (rb >> 8 & 0xFF00FF)) >> 8 & 0xFF00FF) | Div255(g) << 8;
}

static inline void Blend(uint32_t& dst, ImU32 col, uint32_t alpha)
{
    const uint32_t below = dst >> 24;
    if (alpha == 255 || below == 0)
    {
        dst = (col & 0xFFFFFF) | alpha << 24;
        return;
    }
    const uint32_t out_alpha = alpha + Div255(below * (255 - alpha));
    const uint32_t weight = below == 255 ? alpha : (alpha * 255 + out_alpha / 2) / out_alpha;
    dst = MixRgb(dst, col, weight) | out_alpha << 24;
}

static void FillRow(uint32_t* dst, int count, ImU32 col)
{
    const uint32_t alpha = col >> 24;
    if (alpha == 0)
        return;
    if (alpha == 255)
    {
        for (int i = 0; i < count; i++)
            dst[i] = col;
        return;
    }
    uint32_t below = 0xFFFFFFFF;
    for (int i = 0; i < count; i++)
        below &= dst[i];
    // most windows are opaque. this has no division, so it can use vector instructions
    if (below >> 24 == 255)
        for (int i = 0; i < count; i++)
            dst[i] = MixRgb(dst[i], col, alpha) | 0xFF000000;
    else
        // there is often nothing below, or the same as in the pixel before
        for (uint32_t i = 0, last = 0, out = col; i < (uint32_t)count; i++)
        {
            if (dst[i] != last)
            {
                last = out = dst[i];
                Blend(out, col, alpha);
            }
            dst[i] = out;
        }
}

// one color, only alpha changes from pixel to pixel, like in shadows. alpha and step are in 1/65536
static void FadeRow(uint32_t* dst, int count, ImU32 col, int64_t alpha, int64_t step)
{
    const auto to_alpha = [](int64_t v) { return (uint32_t)(ImClamp<int64_t>(v + 0x8000, 0, 255 << 16) >> 16); };
    if (step == 0)
        return FillRow(dst, count, (col & 0xFFFFFF) | to_alpha(alpha) << 24);
    for (int i = 0; i < count; i++, alpha += step)
        if (const uint32_t a = to_alpha(alpha); a != 0)
            Blend(dst[i], col, a);
}

// a position in a texture, in 1/65536 pixels
struct TexPos
{
    int X, Y;
    bool operator==(const TexPos&) const = default;
};

// bilinear. the pixels to the right and below have to exist
static uint32_t Sample(const RasterTexture* tex, TexPos pos)
{
    const uint32_t wx = pos.X >> 8 & 0xFF, wy = pos.Y >> 8 & 0xFF;
    const unsigned char* p = tex->Pixels + (pos.Y >> 16) * tex->Width + (pos.X >> 16);
    const uint32_t top = p[0] * (256 - wx) + p[1] * wx;
    const uint32_t bottom = p[tex->Width] * (256 - wx) + p[tex->Width + 1] * wx;
    return (top * (256 - wy) + bottom * wy + 0x8000) >> 16;
}

static TexPos ClampToTexture(const RasterTexture* tex, TexPos pos)
{
    return { ImClamp(pos.X, 0, ((tex->Width - 1) << 16) - 1), ImClamp(pos.Y, 0, ((tex->Height - 1) << 16) - 1) };
}

static ImU32 Multiply(ImU32 a, ImU32 b)
{
    if (b == IM_COL32_WHITE)
        return a;
    ImU32 out = 0;
    for (int shift = 0; shift < 32; shift += 8)
        out |= Div255((a >> shift & 0xFF) * (b >> shift & 0xFF)) << shift;
    return out;
}

// bilinear too, but the pixels at the edges go on outside
static ImU32 SampleImage(const RasterTexture* tex, TexPos pos)
{
    const int x = ImClamp(pos.X, 0, (tex->Width - 1) << 16), y = ImClamp(pos.Y, 0, (tex->Height - 1) << 16);
    const uint32_t wx = x >> 8 & 0xFF, wy = y >> 8 & 0xFF;
    const int right = wx != 0 ? 1 : 0, below = wy != 0 ? tex->Width : 0;
    const unsigned char* p = tex->Pixels + ((size_t)(y >> 16) * tex->Width + (x >> 16)) * 4;
    ImU32 pixels[4];
    memcpy(&pixels[0], p, 4);
    if ((wx | wy) == 0)
        return pixels[0];
    memcpy(&pixels[1], p + right * 4, 4);
    memcpy(&pixels[2], p + below * 4, 4);
    memcpy(&pixels[3], p + (below + right) * 4, 4);
    const uint32_t weights[4] = { (256 - wx) * (256 - wy), wx * (256 - wy), (256 - wx) * wy, wx * wy };
    // see-through pixels are often black, and that would show around the image. so each color counts as much as its alpha
    uint32_t alpha = 0, r = 0, g = 0, b = 0;
    for (int i = 0; i < 4; i++)
    {
        const uint32_t weight = weights[i] * (pixels[i] >> 24);
        alpha += weight;
        r += weight * (pixels[i] & 0xFF);
        g += weight * (pixels[i] >> 8 & 0xFF);
        b += weight * (pixels[i] >> 16 & 0xFF);
    }
    if (alpha == 0)
        return 0;
    const uint32_t half = alpha / 2;
    return (r + half) / alpha | (g + half) / alpha << 8 | (b + half) / alpha << 16 | (alpha + 0x8000) >> 16 << 24;
}

static void DrawImageRow(uint32_t* dst, int count, ImU32 col, const RasterTexture* tex, TexPos pos, int step)
{
    for (int i = 0; i < count; i++, pos.X += step)
        if (const ImU32 pixel = Multiply(SampleImage(tex, pos), col); pixel >> 24 != 0)
            Blend(dst[i], pixel, pixel >> 24);
}

// step is from one pixel to the next, only to the right
static void DrawTexturedRow(uint32_t* dst, int count, ImU32 col, const RasterTexture* tex, TexPos pos, int step)
{
    const uint32_t alpha = col >> 24;
    const auto is_inside = [&](TexPos p) { return p == ClampToTexture(tex, p); };
    const bool inside = is_inside(pos) && is_inside({ pos.X + step * (count - 1), pos.Y });
    // glyphs line up with the texture
    if (inside && ((pos.X | pos.Y | step) & 0xFFFF) == 0)
    {
        const unsigned char* src = tex->Pixels + (pos.Y >> 16) * tex->Width + (pos.X >> 16);
        for (int i = 0; i < count; i++, src += step >> 16)
            if (*src != 0)
                Blend(dst[i], col, Div255(*src * alpha));
        return;
    }
    for (int i = 0; i < count; i++, pos.X += step)
        if (const uint32_t coverage = Sample(tex, inside ? pos : ClampToTexture(tex, pos)))
            Blend(dst[i], col, Div255(coverage * alpha));
}

// ---- primitives

struct Painter
{
    const RasterChanges& Changes;
    uint32_t*            Pixels;
    int                  Width, Y0, Y1; // the rows that Pixels has

    uint32_t* Row(int y, int x) const { return Pixels + (size_t)(y - Y0) * Width + x; }

    template <typename F>
    void ForEachRow(const IntRect& rect, F&& draw) const { ForEachChangedRow(Changes, { rect.X0, ImMax(rect.Y0, Y0), rect.X1, ImMin(rect.Y1, Y1) }, draw); }

    void Rect(const Primitive& prim) const
    {
        const ImU32 col = prim.P[0].Col;
        const ImVec2 pos = prim.P[0].Pos, uv = prim.P[0].Uv;
        const ImVec2 size = prim.P[2].Pos - pos, uv_size = prim.P[2].Uv - uv;
        if (uv_size.x == 0.0f && uv_size.y == 0.0f && !prim.Tex->IsImage)
        {
            ForEachRow(prim.Bounds, [&](int y, int x0, int x1) { FillRow(Row(y, x0), x1 - x0, col); });
            return;
        }

        const ImVec2 first(prim.Bounds.X0 + 0.5f - pos.x, prim.Bounds.Y0 + 0.5f - pos.y);
        const auto fixed = [](float v) { return (int)ImFloor(v * 65536.0f + 0.5f); };
        const auto fixed_step = [&](float v) { const int step = fixed(v); return ImAbs(step - 0x10000) <= 4 ? 0x10000 : step; };
        const auto fixed_start = [&](float v) { return (fixed(v - 0.5f) + 0x80) & ~0xFF; }; // so that rounding doesn't make it blurry
        const float du = uv_size.x / size.x, dv = uv_size.y / size.y;
        const TexPos start = { fixed_start(uv.x + first.x * du), fixed_start(uv.y + first.y * dv) };
        const int step_x = fixed_step(du), step_y = fixed_step(dv);
        ForEachRow(prim.Bounds, [&](int y, int x0, int x1)
        {
            const TexPos row = { start.X + step_x * (x0 - prim.Bounds.X0), start.Y + step_y * (y - prim.Bounds.Y0) };
            (prim.Tex->IsImage ? DrawImageRow : DrawTexturedRow)(Row(y, x0), x1 - x0, col, prim.Tex, row, step_x);
        });
    }

    void Triangle(const Primitive& prim) const
    {
        const Point (&p)[4] = prim.P;
        const ImVec2 e1 = p[1].Pos - p[0].Pos, e2 = p[2].Pos - p[0].Pos;
        const float area = e1.x * e2.y - e1.y * e2.x;
        if (area == 0.0f)
            return;

        // of p[1] and p[2]
        const ImVec2 weight_dx(e2.y / area, -e1.y / area), weight_dy(-e2.x / area, e1.x / area);
        const ImVec2 uv1 = p[1].Uv - p[0].Uv, uv2 = p[2].Uv - p[0].Uv;
        const bool is_textured = prim.Tex->IsImage || uv1.x != 0.0f || uv1.y != 0.0f || uv2.x != 0.0f || uv2.y != 0.0f;
        const bool is_flat = p[0].Col == p[1].Col && p[0].Col == p[2].Col;
        const bool only_fades = !is_textured && (((p[0].Col ^ p[1].Col) | (p[0].Col ^ p[2].Col)) & 0xFFFFFF) == 0;
        const auto alpha_of = [&](int i) { return (float)(p[i].Col >> 24); };
        const float alpha1 = alpha_of(1) - alpha_of(0), alpha2 = alpha_of(2) - alpha_of(0);
        const int64_t alpha_step = (int64_t)((alpha1 * weight_dx.x + alpha2 * weight_dx.y) * 65536.0f);

        ForEachRow(prim.Bounds, [&](int y, int x0, int x1)
        {
            float left = FLT_MAX, right = -FLT_MAX;
            for (int i = 0; i < 3; i++)
            {
                // from top to bottom, so that triangles round a shared edge the same way
                ImVec2 a = p[i].Pos, b = p[(i + 1) % 3].Pos;
                if (a.y > b.y)
                    ImSwap(a, b);
                const float center = y + 0.5f;
                if (a.y > center || b.y <= center)
                    continue;
                const float x = a.x + (center - a.y) * (b.x - a.x) / (b.y - a.y);
                left = ImMin(left, x);
                right = ImMax(right, x);
            }
            if (left >= right)
                return;
            x0 = ImMax(x0, Raster_GetFirstPixel(left));
            x1 = ImMin(x1, Raster_GetFirstPixel(right));
            if (is_flat && !is_textured)
            {
                if (x0 < x1)
                    FillRow(Row(y, x0), x1 - x0, p[0].Col);
                return;
            }
            const ImVec2 row_weight = weight_dy * (y + 0.5f - p[0].Pos.y);
            if (only_fades)
            {
                // from the same pixel each time, or a part that is drawn again would look a bit different
                const ImVec2 w = row_weight + weight_dx * (prim.Bounds.X0 + 0.5f - p[0].Pos.x);
                const int64_t alpha = (int64_t)((alpha_of(0) + alpha1 * w.x + alpha2 * w.y) * 65536.0f);
                if (x0 < x1)
                    FadeRow(Row(y, x0), x1 - x0, p[0].Col, alpha + alpha_step * (x0 - prim.Bounds.X0), alpha_step);
                return;
            }
            uint32_t* row = Row(y, 0);
            for (int x = x0; x < x1; x++)
            {
                const ImVec2 w = row_weight + weight_dx * (x + 0.5f - p[0].Pos.x);
                ImU32 col = is_flat ? p[0].Col : MixColors(p[0].Col, p[1].Col, p[2].Col, w);
                uint32_t alpha = col >> 24;
                if (is_textured)
                {
                    const ImVec2 uv = p[0].Uv + uv1 * w.x + uv2 * w.y;
                    const TexPos pos = { (int)((uv.x - 0.5f) * 65536.0f), (int)((uv.y - 0.5f) * 65536.0f) };
                    if (prim.Tex->IsImage)
                    {
                        col = Multiply(SampleImage(prim.Tex, pos), col);
                        alpha = col >> 24;
                    }
                    else
                        alpha = Div255(alpha * Sample(prim.Tex, ClampToTexture(prim.Tex, pos)));
                }
                if (alpha != 0)
                    Blend(row[x], col, alpha);
            }
        });
    }

    static ImU32 MixColors(ImU32 a, ImU32 b, ImU32 c, ImVec2 w)
    {
        ImU32 out = 0;
        for (int shift = 0; shift < 32; shift += 8)
        {
            const float va = (float)(a >> shift & 0xFF), vb = (float)(b >> shift & 0xFF), vc = (float)(c >> shift & 0xFF);
            out |= (ImU32)(ImClamp(va + (vb - va) * w.x + (vc - va) * w.y, 0.0f, 255.0f) + 0.5f) << shift;
        }
        return out;
    }
};

// ---- finished pictures

static bool IsOneColor(const uint32_t* pixels, int width)
{
    uint32_t others = 0;
    for (int y = 0; y < RasterLayer::BlockHeight; y++)
        for (int x = 0; x < RasterLayer::BlockWidth; x++)
            others |= pixels[y * width + x] ^ pixels[0];
    return others == 0;
}

// how many lines of a block have to be kept
static int CountLines(const uint32_t* pixels, int width)
{
    if (IsOneColor(pixels, width))
        return 0;
    uint32_t others = 0;
    for (int y = 1; y < RasterLayer::BlockHeight; y++)
        for (int x = 0; x < RasterLayer::BlockWidth; x++)
            others |= pixels[y * width + x] ^ pixels[x];
    return others == 0 ? 1 : RasterLayer::BlockHeight;
}

size_t Raster_GetKeptSize(const uint32_t* pixels, int width, int x0, int x1, int height)
{
    size_t lines = 0;
    for (int y = 0; y < height; y += RasterLayer::BlockHeight)
        for (int x = x0; x < x1; x += RasterLayer::BlockWidth)
            lines += CountLines(pixels + (size_t)y * width + x, width);
    return sizeof(RasterLayer::Row) + lines * sizeof(RasterLayer::Line);
}

void Raster_Keep(const uint32_t* pixels, int width, int x0, int x1, int height, RasterLayer::Row* out)
{
    memset(out, 0, sizeof(*out));
    RasterLayer::Line* const lines = (RasterLayer::Line*)(out + 1);
    int used = 0;
    for (int y = 0; y < height; y += RasterLayer::BlockHeight)
        for (int x = x0; x < x1; x += RasterLayer::BlockWidth)
        {
            const uint32_t* const src = pixels + (size_t)y * width + x;
            RasterLayer::Block& block = out->Blocks[y / RasterLayer::BlockHeight][x / RasterLayer::BlockWidth];
            block.Color = src[0];
            const int count = CountLines(src, width);
            if (count == 0)
                continue;
            block.First = used + 1;
            block.Step = count > 1;
            for (int i = 0; i < count; i++)
                memcpy(lines[used++], src + (size_t)i * width, sizeof(lines[0]));
        }
}

// a line of a block. what is only in one of both pictures becomes see-through, and what is in both stays solid
static void MixPart(uint32_t* dst, const uint32_t* from, uint32_t from_opacity, const uint32_t* to, uint32_t to_opacity)
{
    static constexpr int count = RasterLayer::BlockWidth;
    uint32_t below = 0, from_solid = 0xFFFFFFFF, from_any = 0, to_solid = 0xFFFFFFFF, to_any = 0;
    for (int i = 0; i < count; i++)
    {
        below |= dst[i];
        from_solid &= from[i];
        from_any |= from[i];
        to_solid &= to[i];
        to_any |= to[i];
    }
    if ((from_any | to_any) == 0)
        return;
    const uint32_t sum = ImMin(from_opacity + to_opacity, 255u);
    // most of a menu is solid and has nothing below. these loops can use vector instructions
    if ((from_solid & to_solid) >> 24 == 255 && sum != 0 && (below == 0 || sum == 255))
    {
        const uint32_t weight = (to_opacity * 255 + sum / 2) / sum;
        for (int i = 0; i < count; i++)
            dst[i] = MixRgb(from[i], to[i], weight) | sum << 24;
    }
    else if (to_solid >> 24 == 255 && from_any == 0 && below == 0)
        for (int i = 0; i < count; i++)
            dst[i] = (to[i] & 0xFFFFFF) | to_opacity << 24;
    else if (from_solid >> 24 == 255 && to_any == 0 && below == 0)
        for (int i = 0; i < count; i++)
            dst[i] = (from[i] & 0xFFFFFF) | from_opacity << 24;
    else
        for (int i = 0; i < count; i++)
        {
            const uint32_t a = Div255((from[i] >> 24) * from_opacity), b = Div255((to[i] >> 24) * to_opacity), both = ImMin(a + b, 255u);
            if (both != 0)
                Blend(dst[i], MixRgb(from[i], to[i], ImMin((b * 255 + both / 2) / both, 255u)), both);
        }
}

static void DrawFade(const Painter& painter, const RasterFade& fade)
{
    static constexpr int width = RasterLayer::BlockWidth, height = RasterLayer::BlockHeight;
    const auto find_row = [](const RasterLayer* layer, int tile) { return layer != nullptr ? layer->Rows[tile] : nullptr; };
    for (int y = painter.Y0; y < painter.Y1; y += height)
    {
        const int tile = y / RasterTileSize, block_y = y % RasterTileSize / height;
        const RasterLayer::Row* const from_row = find_row(fade.From, tile), *const to_row = find_row(fade.To, tile);
        if (from_row == nullptr && to_row == nullptr)
            continue;
        for (int x = painter.Changes.X0[tile]; x < painter.Changes.X1[tile]; x += width)
        {
            const auto find_block = [&](const RasterLayer::Row* row) { return row != nullptr ? row->Blocks[block_y][x / width] : RasterLayer::Block{}; };
            const RasterLayer::Block from = find_block(from_row), to = find_block(to_row);
            if ((from.Color | from.First | to.Color | to.First) == 0)
                continue;
            uint32_t from_color[width], to_color[width];
            std::fill_n(from_color, width, from.Color);
            std::fill_n(to_color, width, to.Color);
            const auto find_line = [](const RasterLayer::Row* row, const RasterLayer::Block& block, const uint32_t* color, int i)
            {
                return block.First != 0 ? ((const RasterLayer::Line*)(row + 1))[block.First - 1 + i * block.Step] : color;
            };
            // most lines are the same as the one before, if nothing is below
            const bool is_same = (from.Step | to.Step) == 0 && IsOneColor(painter.Row(y, x), painter.Width);
            for (int i = 0; i < height; i++)
                if (is_same && i > 0)
                    memcpy(painter.Row(y + i, x), painter.Row(y, x), sizeof(RasterLayer::Line));
                else
                    MixPart(painter.Row(y + i, x), find_line(from_row, from, from_color, i), fade.FromOpacity, find_line(to_row, to, to_color, i), fade.ToOpacity);
        }
    }
}

// ---- strips

// what is on layer goes on top of pixels, and is empty after that
static void AddLayer(const Painter& pixels, const Painter& layer, const IntRect& rect, uint32_t opacity)
{
    layer.ForEachRow(rect, [&](int y, int x0, int x1)
    {
        uint32_t* const dst = pixels.Row(y, x0);
        uint32_t* const src = layer.Row(y, x0);
        for (int x = 0; x < x1 - x0; x++)
            if (const uint32_t alpha = Div255((src[x] >> 24) * opacity); alpha != 0)
                Blend(dst[x], src[x], alpha);
        memset(src, 0, (x1 - x0) * sizeof(uint32_t));
    });
}

static void DrawRows(const RasterTarget& target, const RasterScene& scene, const Painter& painter, uint32_t* layer)
{
    const IntRect all = { 0, 0, target.Width, target.Height };
    const auto clear = [&](const Painter& p) { p.ForEachRow(all, [&](int y, int x0, int x1) { memset(p.Row(y, x0), 0, (x1 - x0) * sizeof(uint32_t)); }); };
    Painter on_layer = painter;
    on_layer.Pixels = layer;
    clear(painter);
    if (layer != nullptr)
        clear(on_layer);

    const RasterBatch* last = nullptr; // that was drawn on the layer
    IntRect used = {};
    const auto add_layer = [&]
    {
        if (last != nullptr)
            AddLayer(painter, on_layer, used, last->Opacity);
        last = nullptr;
    };
    const auto draw_fade = [&](const RasterFade& fade)
    {
        add_layer();
        DrawFade(painter, fade);
    };
    ForEachPrimitive(target, scene, painter.Y0, painter.Y1, draw_fade, [&](const Primitive& prim)
    {
        const RasterBatch* const batch = layer != nullptr && prim.Batch->Opacity != 255 ? prim.Batch : nullptr;
        if (last != nullptr && (batch == nullptr || batch->Layer != last->Layer))
            add_layer();
        if (batch != nullptr)
        {
            const IntRect& b = prim.Bounds;
            used = last == nullptr ? b : IntRect{ ImMin(used.X0, b.X0), ImMin(used.Y0, b.Y0), ImMax(used.X1, b.X1), ImMax(used.Y1, b.Y1) };
            last = batch;
        }
        const Painter& p = batch != nullptr ? on_layer : painter;
        if (prim.IsRect)
            p.Rect(prim);
        else
            p.Triangle(prim);
    });
    add_layer();
}

void Raster_DrawStrip(const RasterTarget& target, const RasterScene& scene, const RasterChanges& changes, uint32_t* pixels, uint32_t* layer, int y0, int y1)
{
    if (std::all_of(scene.Batches, scene.Batches + scene.Count, [](const RasterBatch& batch) { return batch.Opacity == 255; }))
        layer = nullptr;
    // the layer only has space for some rows
    const int step = layer != nullptr ? RasterTileSize : y1 - y0;
    for (int y = y0; y < y1; y += step)
        DrawRows(target, scene, { changes, pixels + (size_t)(y - y0) * target.Width, target.Width, y, ImMin(y + step, y1) }, layer);
}
