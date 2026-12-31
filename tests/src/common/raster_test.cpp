// runs the renderer on a pc

#define IMGUI_DEFINE_MATH_OPERATORS
#include "raster.h"
#include "../../check.h"
#include "imgui_internal.h"
#include <algorithm>
#include <functional>
#include <stdlib.h>
#include <vector>

typedef uint32_t u32;

struct Picture
{
    int Width, Height;
    std::vector<u32> Pixels;
    u32 At(int x, int y) const { return Pixels[y * Width + x]; }
};

static Picture Draw(std::function<void(ImDrawList*)> draw, int width = 1280, int height = 720)
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280, 720);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
    const float scale = width == 1920 ? 1.5f : 1.0f;
    io.DisplayFramebufferScale = ImVec2(scale, scale);
    ImGui::NewFrame();
    draw(ImGui::GetForegroundDrawList());
    ImGui::Render();
    const RasterScene scene = Raster_GetScene(ImGui::GetDrawData());
    Picture picture = { width, height, std::vector<u32>(width * height) };
    RasterContent before = {}, after;
    const RasterTarget target = { width, height };
    Raster_GetContent(target, scene, &after);
    Raster_DrawStrip(target, scene, Raster_FindChanges(target, before, after), picture.Pixels.data(), nullptr, 0, height);
    ImGui::DestroyContext();
    return picture;
}

static bool Near(u32 a, u32 b, int tolerance)
{
    for (int i = 0; i < 32; i += 8)
        if (abs((int)(a >> i & 0xFF) - (int)(b >> i & 0xFF)) > tolerance)
            return false;
    return true;
}

static void TestRaster()
{
    const ImU32 red = IM_COL32(255, 0, 0, 128);
    Picture p = Draw([&](ImDrawList* l) { l->AddRectFilled(ImVec2(10, 10), ImVec2(20, 20), red); });
    Check(p.At(10, 10) == red && p.At(19, 19) == red && p.At(9, 10) == 0 && p.At(20, 19) == 0, "colors keep their value on a transparent screen");

    const auto on = [&](ImU32 background) { return Draw([&](ImDrawList* l) { l->AddRectFilled(ImVec2(0, 0), ImVec2(320, 200), background); l->AddRectFilled(ImVec2(10, 10), ImVec2(20, 20), red); }); };
    p = on(IM_COL32(0, 0, 255, 255));
    Check(Near(p.At(15, 15), IM_COL32(128, 0, 127, 255), 1), "blending on an opaque background");
    p = on(IM_COL32(0, 0, 255, 128));
    Check(Near(p.At(15, 15), IM_COL32(170, 0, 85, 192), 1), "blending on a translucent background");

    // a hole or a pixel drawn twice would have a different color
    p = Draw([&](ImDrawList* l) { l->Flags = 0; l->AddCircleFilled(ImVec2(100.3f, 90.7f), 60.0f, red, 37); });
    bool even = true;
    int covered = 0;
    for (u32 pixel : p.Pixels)
    {
        even &= pixel == 0 || pixel == red;
        covered += pixel != 0;
    }
    Check(even && abs(covered - 11250) < 60, "triangles that share an edge have no gaps and don't overlap");

    p = Draw([&](ImDrawList* l)
    {
        l->PushClipRect(ImVec2(50, 50), ImVec2(60, 60));
        l->AddCircleFilled(ImVec2(55, 55), 40.0f, red);
        l->AddText(nullptr, 40.0f, ImVec2(40, 40), red, "clip");
        l->PopClipRect();
    });
    bool inside = true;
    for (int y = 0; y < p.Height; y++)
        for (int x = 0; x < p.Width; x++)
            inside &= p.At(x, y) == 0 || (x >= 50 && x < 60 && y >= 50 && y < 60);
    Check(inside && p.At(55, 51) != 0, "clipping");

    const auto text_at = [&](float at) { return Draw([&](ImDrawList* l) { l->AddText(nullptr, 20.0f, ImVec2(100, at), IM_COL32_WHITE, "Sharp text"); }, 1920, 1080); };
    const Picture even_text = text_at(100), odd_text = text_at(101);
    const auto is_moved_by = [&](int rows) { return std::equal(even_text.Pixels.begin(), even_text.Pixels.end() - rows * 1920, odd_text.Pixels.begin() + rows * 1920); };
    Check(is_moved_by(1) || is_moved_by(2), "at 1080p, text is as sharp between two pixels");
}

// red on the left, blue on the right, with a see-through black frame that is one pixel wide
struct TestImage : ImTextureData
{
    TestImage(int width, int height)
    {
        Create(ImTextureFormat_RGBA32, width, height);
        for (int y = 1; y < height - 1; y++)
            for (int x = 1; x < width - 1; x++)
                At(x, y) = x < width / 2 ? IM_COL32(255, 0, 0, 255) : IM_COL32(0, 0, 255, 255);
    }
    ImU32& At(int x, int y) { return ((ImU32*)Pixels)[y * Width + x]; }
};

static void TestImages()
{
    TestImage image(30, 20);
    image.At(0, 0) = IM_COL32(1, 2, 3, 4);
    image.At(29, 19) = IM_COL32(200, 150, 100, 50);
    const ImTextureRef tex = image.GetTexRef();
    const auto draw = [&](std::function<void(ImDrawList*)> draw_list)
    {
        // the context only lives in Draw
        const Picture picture = Draw([&](ImDrawList* l) { ImGui::RegisterUserTexture(&image); draw_list(l); }, 1920, 1080);
        image.RefCount = 0;
        image.Status = ImTextureStatus_WantCreate;
        return picture;
    };
    const auto is_same = [&](const Picture& p, int left, int top)
    {
        bool same = true;
        for (int y = 0; y < image.Height; y++)
            for (int x = 0; x < image.Width; x++)
                same &= p.At(left + x, top + y) == (image.At(x, y) >> 24 != 0 ? image.At(x, y) : 0);
        return same;
    };
    Picture p = draw([&](ImDrawList* l) { l->AddImage(tex, ImVec2(100, 100), ImVec2(120, 100 + 40 / 3.0f)); });
    Check(is_same(p, 150, 150) && p.At(180, 160) == 0 && p.At(149, 160) == 0, "an image in its own size keeps all pixels, up to its last one");

    p = draw([&](ImDrawList* l) { l->AddImage(tex, ImVec2(100, 100), ImVec2(120, 100 + 40 / 3.0f), ImVec2(0, 0), ImVec2(1, 1), IM_COL32(128, 255, 255, 128)); });
    Check(p.At(155, 155) == IM_COL32(128, 0, 0, 128) && p.At(175, 155) == IM_COL32(0, 0, 255, 128), "it can be tinted and see-through");

    p = draw([&](ImDrawList* l) { l->AddImage(tex, ImVec2(100, 100), ImVec2(140, 100 + 80 / 3.0f), ImVec2(-0.5f, -0.5f), ImVec2(1.5f, 1.5f)); });
    Check(p.At(150, 150) == image.At(0, 0) && p.At(209, 189) == image.At(29, 19) && p.At(166, 162) == image.At(1, 2), "outside of an image, its edges go on");

    p = draw([&](ImDrawList* l) { l->AddImage(tex, ImVec2(100, 100), ImVec2(400, 300)); });
    bool clean = true, soft = false;
    for (int y = 200; y < 440; y++) // below the corner with another color
        for (int x = 160; x < 300; x++)
        {
            const u32 pixel = p.At(x, y);
            clean &= pixel >> 24 == 0 || (pixel & 0xFFFFFF) == 0xFF;
            soft |= pixel >> 24 > 100 && pixel >> 24 < 150;
        }
    Check(clean && soft, "a larger one is smooth, and see-through pixels don't make its edges darker");
    const Picture rounded = draw([&](ImDrawList* l) { l->AddImageRounded(tex, ImVec2(100, 100), ImVec2(400, 300), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 40); });
    bool same = true;
    for (int y = 220; y < 380; y++)
        for (int x = 220; x < 530; x++)
            same &= Near(p.At(x, y), rounded.At(x, y), 3);
    Check(same && rounded.At(152, 152) == 0, "one with round corners looks the same inside of them");
}

// a buffer that is only updated has to look the same as one that is drawn from nothing
static void TestUpdates()
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280, 720);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
    static constexpr int width = 1920, height = 1080, strip_height = 2 * RasterTileSize;
    const float scale = height / 720.0f;
    io.DisplayFramebufferScale = ImVec2(scale, scale);
    static constexpr RasterTarget target = { width, height };
    std::vector<u32> updated(width * height), fresh(width * height), strip(width * strip_height);
    static RasterContent content, next, nothing;
    content = {};
    const uint64_t first_id = Raster_NewTextureId();
    bool same = true, flushed = true, partly = false;
    for (int frame = 0; frame < 40; frame++)
    {
        io.DeltaTime = 0.1f;
        ImGui::GetStyle().FontScaleMain = 1.0f + frame / 10 * 0.7f; // the font needs new textures
        io.AddMousePosEvent(100.0f + frame * 20, 60.0f + frame * 12);
        io.AddMouseWheelEvent(0.0f, frame % 7 == 0 ? -1.0f : 0.0f);
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(500.0f - frame / 10 * 30.3f, 20));
        ImGui::ShowDemoWindow();
        ImGui::SetNextWindowBgAlpha(0.4f);
        ImGui::Begin("small");
        ImGui::Text("frame %d", frame);
        float color[4] = { 0.2f, 0.5f, frame / 40.0f, 0.7f };
        ImGui::ColorPicker4("color", color);
        ImGui::End();
        // like a shadow, and a part of it is drawn again when the window over it changes
        ImGui::GetBackgroundDrawList()->AddRectFilledMultiColor(ImVec2(10.3f, 20), ImVec2(1200, 700.7f), IM_COL32(0, 0, 0, 200), IM_COL32_BLACK_TRANS, IM_COL32(0, 0, 0, 90), IM_COL32(0, 0, 0, 30));
        ImGui::Render();
        const RasterScene scene = Raster_GetScene(ImGui::GetDrawData());
        const std::vector<u32> before = updated;
        Raster_GetContent(target, scene, &next);
        const RasterChanges changes = Raster_FindChanges(target, content, next);
        std::atomic<int> next_strip = 0;
        Raster_Draw(target, scene, changes, strip.data(), nullptr, strip_height, next_strip, [&](int x0, int y0, int x1, int y1)
        {
            for (int y = y0; y < y1; y++)
                std::copy_n(&strip[y % strip_height * width + x0], x1 - x0, &updated[y * width + x0]);
        });
        content = next;
        std::fill(fresh.begin(), fresh.end(), 0);
        Raster_DrawStrip(target, scene, Raster_FindChanges(target, nothing, next), fresh.data(), nullptr, 0, height);
        same &= updated == fresh;
        size_t changed = 0;
        for (int y = 0; y < height; y++)
        {
            const int x0 = changes.X0[y / RasterTileSize], x1 = changes.X1[y / RasterTileSize];
            changed += ImMax(0, x1 - x0);
            for (int x = 0; x < width; x++)
                flushed &= (x >= x0 && x < x1) || before[y * width + x] == updated[y * width + x];
        }
        partly |= frame > 5 && changed < updated.size() / 4;
    }
    Check(same, "drawing only what changed, in strips, looks the same");
    Check(flushed && partly, "it reports the part that changed, and leaves the rest alone");
    Check(Raster_NewTextureId() > first_id + 2 && ImGui::GetPlatformIO().Textures.Size == 1, "old textures of the font are gone");
    ImGui::DestroyContext();
}

// in one color, which is quicker
static void TestFading()
{
    const Picture p = Draw([](ImDrawList* l)
    {
        l->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(256, 20), IM_COL32(9, 8, 7, 0), IM_COL32(9, 8, 7, 255), IM_COL32(9, 8, 7, 255), IM_COL32(9, 8, 7, 0));
        l->AddRectFilledMultiColor(ImVec2(300, 0), ImVec2(320, 256), IM_COL32(9, 8, 7, 0), IM_COL32(9, 8, 7, 0), IM_COL32(9, 8, 7, 255), IM_COL32(9, 8, 7, 255));
    });
    bool right = true, down = true;
    for (int i = 1; i < 255; i++)
    {
        right &= Near(p.At(i, 10), IM_COL32(9, 8, 7, i), 1);
        down &= Near(p.At(310, i), IM_COL32(9, 8, 7, i), 1);
    }
    Check(right && down, "a color can fade out to the side and down");
}

// a window over a solid box, both in one layer
static void TestLayers()
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280, 720);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
    ImGui::NewFrame();
    ImDrawList* list = ImGui::GetForegroundDrawList();
    const auto add_box = [&](float x0, float y0, float x1, float y1, ImU32 color)
    {
        list->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), color);
        list->AddDrawCmd();
    };
    static constexpr ImU32 red = IM_COL32(255, 0, 0, 255), green = IM_COL32(0, 255, 0, 255), blue = IM_COL32(0, 0, 255, 255);
    add_box(0, 0, 100, 300, blue);
    add_box(50, 0, 200, 300, red);
    add_box(150, 0, 200, 300, green);
    ImGui::Render();
    const RasterScene solid = Raster_GetScene(ImGui::GetDrawData());
    std::vector<RasterBatch> batches(solid.Batches, solid.Batches + solid.Count);
    static constexpr RasterTarget target = { 1280, 720 };
    static RasterContent nothing, content, other;
    std::vector<u32> pixels(1280 * 720), layer(1280 * RasterTileSize);
    const auto draw = [&](int opacity)
    {
        batches[1].Opacity = batches[2].Opacity = opacity;
        batches[1].Layer = batches[2].Layer = 1;
        const RasterScene scene = { batches.data(), (int)batches.size() };
        Raster_GetContent(target, scene, &content);
        Raster_DrawStrip(target, scene, Raster_FindChanges(target, nothing, content), pixels.data(), layer.data(), 0, 720);
    };
    Check(solid.Count == 3, "three boxes");
    draw(51);
    const auto at = [&](int x, int y) { return pixels[y * 1280 + x]; };
    bool even = true;
    for (int y = 0; y < 300; y++)
        even &= at(20, y) == blue && Near(at(70, y), IM_COL32(51, 0, 204, 255), 1) && at(120, y) == IM_COL32(255, 0, 0, 51) && at(170, y) == IM_COL32(0, 255, 0, 51);
    Check(even && at(20, 300) == 0 && at(170, 300) == 0, "a layer fades as a whole, and what it covers doesn't show through it");
    other = content;
    draw(52);
    Check(content != other && content.Tiles[0][0] == other.Tiles[0][0], "another opacity is a change, but only where the layer is");
    batches[2].Layer = 2;
    batches[2].Opacity = 51;
    Raster_DrawStrip(target, { batches.data(), 3 }, Raster_FindChanges(target, nothing, content), pixels.data(), layer.data(), 0, 720);
    Check(at(170, 10) >> 24 > 80, "two layers are on top of each other");

    // red fades into green, which also covers a part of it. blue is below both
    for (RasterBatch& batch : batches)
        batch.Opacity = 255;
    static RasterLayer pages[2];
    std::vector<std::vector<uint64_t>> memory;
    size_t size = 0;
    for (int i = 0; i < 2; i++)
    {
        const RasterScene page = { &batches[1 + i], 1 };
        Raster_GetContent(target, page, &pages[i].Content);
        Raster_DrawStrip(target, page, Raster_FindChanges(target, nothing, pages[i].Content), pixels.data(), layer.data(), 0, 720);
        for (int y = 0; y < 720; y += RasterTileSize)
        {
            const u32* const row = &pixels[y * 1280];
            const int height = std::min(720 - y, RasterTileSize);
            // nothing clears what isn't in the page
            const RasterChanges changes = Raster_FindChanges(target, nothing, pages[i].Content);
            const int x0 = changes.X0[y / RasterTileSize], x1 = changes.X1[y / RasterTileSize];
            if (x0 >= x1)
                continue;
            const size_t row_size = Raster_GetKeptSize(row, 1280, x0, x1, height);
            size += row_size - sizeof(RasterLayer::Row);
            memory.emplace_back(row_size / 8);
            pages[i].Rows[y / RasterTileSize] = (RasterLayer::Row*)memory.back().data();
            Raster_Keep(row, 1280, x0, x1, height, pages[i].Rows[y / RasterTileSize]);
        }
    }
    Check(size > 0 && size < 100000, "a finished picture only needs memory for what isn't in one color");
    RasterFade fade = { &pages[0], &pages[1], 155, 100 };
    RasterBatch fading = {};
    fading.Fade = &fade;
    const auto draw_fade = [&](std::vector<RasterBatch> scene)
    {
        std::fill(pixels.begin(), pixels.end(), 0);
        Raster_GetContent(target, { scene.data(), (int)scene.size() }, &content);
        Raster_DrawStrip(target, { scene.data(), (int)scene.size() }, Raster_FindChanges(target, nothing, content), pixels.data(), layer.data(), 0, 720);
    };
    draw_fade({ batches[0], fading });
    Check(Near(at(170, 10), IM_COL32(155, 100, 0, 255), 1) && at(120, 10) == IM_COL32(255, 0, 0, 155) && Near(at(70, 10), IM_COL32(155, 0, 100, 255), 1) && at(20, 10) == blue &&
          Near(at(170, 299), IM_COL32(155, 100, 0, 255), 1) && at(170, 300) == 0,
          "when one picture fades into another, it stays solid where both are, and only fades where one is");
    other = content;
    fade.ToOpacity = 99;
    draw_fade({ batches[0], fading });
    Check(content != other && content.Tiles[0][0] == other.Tiles[0][0], "each step is a change, but only where the pictures are");
    fade = { nullptr, &pages[1], 0, 51 };
    draw_fade({ fading });
    const bool comes = at(170, 10) == IM_COL32(0, 255, 0, 51) && at(120, 10) == 0;
    fade = { &pages[0], nullptr, 51, 0 };
    draw_fade({ fading, batches[2] });
    Check(comes && at(120, 10) == IM_COL32(255, 0, 0, 51) && at(170, 10) == green, "one alone fades too, and others can be in front of it");
    ImGui::DestroyContext();
}

int main()
{
    TestRaster();
    TestFading();
    TestLayers();
    TestImages();
    TestUpdates();
    return CheckResult();
}
