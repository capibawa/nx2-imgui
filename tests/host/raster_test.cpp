// runs the renderer on a pc

#define IMGUI_DEFINE_MATH_OPERATORS
#include "plugin_picture.h"
#include "../check.h"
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

// the way it gets from a plugin to the screen
static RasterScene ReadScene(PluginPicture* picture)
{
    static std::vector<char> memory(0x200000);
    const char* error = picture->Read(memory.data(), Picture_Write(memory.data(), memory.size()));
    if (error != nullptr)
        Check(false, error);
    return picture->GetScene();
}

static Picture Draw(bool rotated, std::function<void(ImDrawList*)> draw, int width = 1280, int height = 720)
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
    PluginPicture drawn = {};
    const RasterScene scene = ReadScene(&drawn);
    if (rotated && width == 1920)
        width = 1080; // the real size
    Picture picture = { rotated ? height : width, rotated ? width : height, std::vector<u32>(width * height) };
    RasterContent before = {}, after;
    const RasterTarget target = { picture.Pixels.data(), picture.Width, picture.Height, picture.Width, rotated };
    Raster_GetContent(target, scene, &after);
    Raster_Draw(target, scene, before, after);
    drawn.Clear();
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
    Picture p = Draw(false, [&](ImDrawList* l) { l->AddRectFilled(ImVec2(10, 10), ImVec2(20, 20), red); });
    Check(p.At(10, 10) == red && p.At(19, 19) == red && p.At(9, 10) == 0 && p.At(20, 19) == 0, "colors keep their value on a transparent screen");

    const auto on = [&](ImU32 background) { return Draw(false, [&](ImDrawList* l) { l->AddRectFilled(ImVec2(0, 0), ImVec2(320, 200), background); l->AddRectFilled(ImVec2(10, 10), ImVec2(20, 20), red); }); };
    p = on(IM_COL32(0, 0, 255, 255));
    Check(Near(p.At(15, 15), IM_COL32(128, 0, 127, 255), 1), "blending on an opaque background");
    p = on(IM_COL32(0, 0, 255, 128));
    Check(Near(p.At(15, 15), IM_COL32(170, 0, 85, 192), 1), "blending on a translucent background");

    // a hole or a pixel drawn twice would have a different color
    p = Draw(false, [&](ImDrawList* l) { l->Flags = 0; l->AddCircleFilled(ImVec2(100.3f, 90.7f), 60.0f, red, 37); });
    bool even = true;
    int covered = 0;
    for (u32 pixel : p.Pixels)
    {
        even &= pixel == 0 || pixel == red;
        covered += pixel != 0;
    }
    Check(even && abs(covered - 11250) < 60, "triangles that share an edge have no gaps and don't overlap");

    p = Draw(false, [&](ImDrawList* l)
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

    const auto text_at = [&](float at) { return Draw(false, [&](ImDrawList* l) { l->AddText(nullptr, 20.0f, ImVec2(100, at), IM_COL32_WHITE, "Sharp text"); }, 1920, 1080); };
    const Picture even_text = text_at(100), odd_text = text_at(101);
    const auto is_moved_by = [&](int rows) { return std::equal(even_text.Pixels.begin(), even_text.Pixels.end() - rows * 1920, odd_text.Pixels.begin() + rows * 1920); };
    Check(is_moved_by(1) || is_moved_by(2), "at 1080p, text is as sharp between two pixels");

    const auto scene = [&](ImDrawList* l)
    {
        l->AddRectFilledMultiColor(ImVec2(10, 10), ImVec2(150, 90), IM_COL32(255, 0, 0, 255), IM_COL32(0, 255, 0, 255), IM_COL32(0, 0, 255, 255), IM_COL32(255, 255, 255, 255));
        l->AddText(nullptr, 30.0f, ImVec2(20, 100), IM_COL32_WHITE, "Rotated 123");
        l->AddTriangleFilled(ImVec2(200, 20), ImVec2(300, 60), ImVec2(230, 150), red);
        l->AddLine(ImVec2(180, 180), ImVec2(310, 120), IM_COL32_WHITE, 3.0f);
    };
    const Picture upright = Draw(false, scene, 1024, 576), rotated = Draw(true, scene, 1024, 576);
    int different = 0;
    for (int y = 0; y < 576; y++)
        for (int x = 0; x < 1024; x++)
            different += !Near(upright.At(x, y), rotated.At(y, 1023 - x), 12);
    Check(different < 40, "handheld shows the same picture, turned");

    // as if the sharp picture was made smaller from left to right
    const auto text = [&](ImDrawList* l)
    {
        l->AddRectFilled(ImVec2(0, 0), ImVec2(1280, 720), IM_COL32_BLACK);
        for (int i = 0; i < 20; i++)
            l->AddText(nullptr, i % 2 ? 13.0f : 20.0f, ImVec2(20.0f + i * 2, 21.0f + i * 31), IM_COL32_WHITE, "The quick brown fox jumps over the lazy dog 0123456789 illicit (1.93.1) & Scrolling");
    };
    const Picture docked = Draw(false, text, 1920, 1080), handheld = Draw(true, text, 1920, 1080);
    double error = 0.0;
    int count = 0;
    for (int y = 0; y < 1080; y++)
        for (int x = 0; x < 1080; x++)
        {
            const float from = x * 1920 / 1080.0f, to = (x + 1) * 1920 / 1080.0f;
            float expected = 0.0f;
            for (int i = (int)from; i < to && i < 1920; i++)
                expected += (docked.At(i, y) & 0xFF) * (ImMin(to, i + 1.0f) - ImMax(from, (float)i)) / (to - from);
            const float difference = expected - (handheld.At(y, 1079 - x) & 0xFF);
            error += difference * difference;
            count += expected > 0.0f;
        }
    error = sqrt(error / count);
    Check(count > 0 && error < 31.5, "handheld text is as sharp as it can be");
}

// a buffer that is only updated has to look the same as one that is drawn from nothing
static void TestUpdates()
{
    for (const ImVec2 size : { ImVec2(1920, 1080), ImVec2(1080, 1080) })
    {
        const bool rotated = size.x == size.y;
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1280, 720);
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
        const int width = (int)size.x, height = (int)size.y;
        const float scale = 1.5f;
        io.DisplayFramebufferScale = ImVec2(scale, scale);
        std::vector<u32> updated(width * height), fresh(width * height);
        static RasterContent content, next, nothing;
        content = {};
        PluginPicture picture = {};
        bool same = true, flushed = true, partly = false;
        for (int frame = 0; frame < 40; frame++)
        {
            io.DeltaTime = 0.1f;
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
            ImGui::Render();
            const RasterScene scene = ReadScene(&picture);
            const std::vector<u32> before = updated;
            Raster_GetContent({ updated.data(), width, height, width, rotated }, scene, &next);
            const RasterChanges changes = Raster_Draw({ updated.data(), width, height, width, rotated }, scene, content, next);
            content = next;
            std::fill(fresh.begin(), fresh.end(), 0);
            Raster_Draw({ fresh.data(), width, height, width, rotated }, scene, nothing, next);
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
        Check(same, rotated ? "handheld, drawing only what changed looks the same" : "docked, drawing only what changed looks the same");
        Check(flushed && partly, "it reports the part that changed, and leaves the rest alone");
        picture.Clear();
        ImGui::DestroyContext();
    }
}

int main()
{
    TestRaster();
    TestUpdates();
    return CheckResult();
}
