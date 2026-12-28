// what the overlay makes of the pictures of plugins, good and broken

#include "plugin_picture.h"
#include "../../check.h"
#include <math.h>
#include <random>
#include <string.h>
#include <vector>

static std::vector<char> g_Memory(0x200000);

static std::vector<char> DrawFrame(bool all_open)
{
    ImGui::GetIO().DeltaTime = 0.1f;
    ImGui::NewFrame();
    ImGui::SetNextWindowSize(ImVec2(660, 680));
    ImGui::ShowDemoWindow();
    if (all_open)
    {
        ImGui::ShowMetricsWindow();
        ImGui::ShowStyleEditor();
        ImGui::ShowDebugLogWindow();
    }
    ImGui::Render();
    const size_t size = Picture_Write(g_Memory.data(), g_Memory.size());
    return { g_Memory.begin(), g_Memory.begin() + size };
}

static void Start()
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280, 720);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
    io.Fonts->TexMaxWidth = io.Fonts->TexMaxHeight = RasterMaxTextureSize;
}

static void DrawScene(const PluginPicture& picture)
{
    static std::vector<uint32_t> pixels(1280 * 720);
    static RasterContent nothing, content;
    static constexpr RasterTarget target = { 1280, 720 };
    Raster_GetContent(target, picture.GetScene(), &content);
    Raster_DrawStrip(target, picture.GetScene(), Raster_FindChanges(target, nothing, content), pixels.data(), 0, 720);
}

static void TestTextures()
{
    Start();
    PluginPicture picture = {};
    const std::vector<char> first = DrawFrame(false), second = DrawFrame(false);
    Check(picture.Read(first.data(), first.size()) == nullptr && picture.Read(second.data(), second.size()) == nullptr && picture.GetScene().Count > 0, "a picture arrives");
    Check(second.size() < first.size() - 0x4000, "textures are only sent when they change");
    Check(picture.IsSame(second.data(), second.size()) && !picture.IsSame(first.data(), first.size()) && !picture.IsSame(second.data(), second.size() - 1), "the same picture is recognized");

    PluginPicture other = {};
    Check(other.Read(second.data(), second.size()) == nullptr && other.GetScene().Count == 0, "without its texture, nothing is drawn");
    Picture_ResetTextures();
    const std::vector<char> again = DrawFrame(false);
    Check(other.Read(again.data(), again.size()) == nullptr && other.GetScene().Count > 0, "after connecting again, it has them all");
    other.Clear();

    // glyphs in many sizes make the texture grow, and the old ones have to go
    bool ok = true, same = true;
    for (int i = 0; i < 60; i++)
    {
        ImGui::GetStyle().FontScaleMain = 1.0f + i * 0.03f;
        const std::vector<char> frame = DrawFrame(i % 2 == 0);
        ok &= !frame.empty() && picture.Read(frame.data(), frame.size()) == nullptr;
        for (int n = 0; n < picture.GetScene().Count; n++)
        {
            const RasterTexture* copy = &picture.GetScene().Batches[n].Tex;
            bool found = false;
            for (const ImTextureData* tex : ImGui::GetPlatformIO().Textures)
                found |= tex->Pixels != nullptr && copy->Width == tex->Width && copy->Height == tex->Height && memcmp(copy->Pixels, tex->Pixels, tex->Width * tex->Height) == 0;
            same &= found;
        }
    }
    Check(ok, "textures can grow");
    Check(same, "no glyphs get lost when they grow");
    picture.Clear();

    const size_t small = Picture_Write(g_Memory.data(), 100);
    Check(small == 0, "a picture that doesn't fit isn't written");
    ImGui::DestroyContext();
}

static void TestBroken()
{
    Start();
    const std::vector<char> good = DrawFrame(true);
    const auto read = [&](auto change, size_t size)
    {
        std::vector<char> bad = good;
        PictureHeader* header = (PictureHeader*)bad.data();
        PictureCmd* cmds = (PictureCmd*)(header + 1);
        ImDrawVert* vtx = (ImDrawVert*)(cmds + header->CmdCount);
        ImDrawIdx* idx = (ImDrawIdx*)(vtx + header->VtxCount);
        PictureTexture* tex = (PictureTexture*)((char*)(vtx + header->VtxCount) + Picture_Align(header->IdxCount * sizeof(ImDrawIdx)));
        change(header, cmds, vtx, idx, tex);
        bad.resize(size);
        PluginPicture picture = {};
        const bool refused = picture.Read(bad.data(), bad.size()) != nullptr && picture.GetScene().Count == 0;
        picture.Clear();
        return refused;
    };
    typedef PictureHeader H;
    typedef PictureCmd C;
    typedef PictureTexture T;
    const size_t all = good.size();
    Check(!read([](H*, C*, ImDrawVert*, ImDrawIdx*, T*) {}, all), "an unchanged one is fine");
    bool refused = true;
    for (size_t size = 0; size < all; size += 997)
        refused &= read([](H*, C*, ImDrawVert*, ImDrawIdx*, T*) {}, size);
    Check(refused, "cut off anywhere");
    Check(read([](H* h, C*, ImDrawVert*, ImDrawIdx*, T*) { h->CmdCount = 0xFFFFFFFF; }, all) &&
          read([](H* h, C*, ImDrawVert*, ImDrawIdx*, T*) { h->VtxCount = 0xFFFFFFFF; }, all) &&
          read([](H* h, C*, ImDrawVert*, ImDrawIdx*, T*) { h->IdxCount = 0xFFFFFFFF; }, all) &&
          read([](H* h, C*, ImDrawVert*, ImDrawIdx*, T*) { h->TextureCount = 0xFFFFFFFF; }, all), "wrong counts");
    Check(read([](H*, C* c, ImDrawVert*, ImDrawIdx*, T*) { c->VtxOffset = 0xFFFFFFFF; }, all) &&
          read([](H*, C* c, ImDrawVert*, ImDrawIdx*, T*) { c->IdxOffset = 0xFFFFFFFF; }, all) &&
          read([](H*, C* c, ImDrawVert*, ImDrawIdx*, T*) { c->ElemCount = 0xFFFFFFFF; }, all) &&
          read([](H*, C* c, ImDrawVert*, ImDrawIdx*, T*) { c->ElemCount--; }, all), "wrong commands");
    Check(read([](H* h, C* c, ImDrawVert*, ImDrawIdx* i, T*) { c->VtxOffset = h->VtxCount - 1; i[c->IdxOffset] = 1; }, all), "an index past the end");
    Check(read([](H*, C*, ImDrawVert* v, ImDrawIdx*, T*) { v->uv.x = 1.5f; }, all) &&
          read([](H*, C*, ImDrawVert* v, ImDrawIdx*, T*) { v->uv.y = NAN; }, all), "a position outside of the texture");
    Check(read([](H*, C*, ImDrawVert*, ImDrawIdx*, T* t) { t->Width = 1 << 30; }, all) &&
          read([](H*, C*, ImDrawVert*, ImDrawIdx*, T* t) { t->Height = -1; }, all) &&
          read([](H*, C*, ImDrawVert*, ImDrawIdx*, T* t) { t->X = t->Width; }, all) &&
          read([](H*, C*, ImDrawVert*, ImDrawIdx*, T* t) { t->Y = -1; }, all) &&
          read([](H*, C*, ImDrawVert*, ImDrawIdx*, T* t) { t->H = 0x7FFFFFFF; }, all) &&
          read([](H*, C*, ImDrawVert*, ImDrawIdx*, T* t) { t->Id = 0; }, all), "wrong textures");

    Check(read([](H* h, C* c, ImDrawVert*, ImDrawIdx*, T*) { c->IdxOffset = 0; c->ElemCount = h->IdxCount / 3 * 3; }, all), "indices that are used twice");
    Check(read([](H*, C*, ImDrawVert* v, ImDrawIdx*, T*) { v->pos.x = INFINITY; }, all) &&
          read([](H*, C*, ImDrawVert* v, ImDrawIdx*, T*) { v->pos.y = NAN; }, all), "a position that isn't a number");

    // would take seconds to draw
    ImGui::NewFrame();
    for (int i = 0; i < 100; i++)
        ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(-10, -10), ImVec2(2000, 2000), IM_COL32(255, 255, 255, 10));
    ImGui::Render();
    PluginPicture huge = {};
    const char* error = huge.Read(g_Memory.data(), Picture_Write(g_Memory.data(), g_Memory.size()));
    Check(error != nullptr && strstr(error, "on top of each other") != nullptr, "too many large shapes");
    huge.Clear();

    // whatever gets through has to be safe to draw. the sanitizers stop the test if it isn't
    std::mt19937 random(1);
    int drawn = 0;
    PluginPicture picture = {};
    for (int i = 0; i < 400; i++)
    {
        std::vector<char> bad = good;
        for (int n = random() % 4; n >= 0; n--)
            bad[random() % 2 == 0 ? random() % bad.size() : random() % 0x400] = (char)random();
        if (picture.Read(bad.data(), bad.size()) == nullptr)
        {
            DrawScene(picture);
            drawn++;
        }
        if (i % 50 == 0)
            picture.Clear();
    }
    picture.Clear();
    Check(drawn > 20 && drawn < 400, "random damage is refused or harmless");
    ImGui::DestroyContext();
}

int main()
{
    TestTextures();
    TestBroken();
    return CheckResult();
}
