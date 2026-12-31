// what the overlay makes of the pictures of plugins, good and broken

#include "plugin_picture.h"
#include "heap.h"
#include "imgui_internal.h"
#include "../../check.h"
#include <math.h>
#include <random>
#include <string.h>
#include <vector>

static std::vector<char> g_Memory(0x200000);
static bool g_HasMemory = true;
bool Heap_HasRoom(size_t) { return g_HasMemory; }

static std::vector<char> DrawFrame(bool all_open, ImTextureData* image = nullptr)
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
    if (image != nullptr)
        ImGui::GetForegroundDrawList()->AddImageRounded(image->GetTexRef(), ImVec2(700, 100), ImVec2(1000, 400), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 20);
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
    Raster_DrawStrip(target, picture.GetScene(), Raster_FindChanges(target, nothing, content), pixels.data(), nullptr, 0, 720);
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

static bool g_HasMore;

static ImTextureData* AddImage(int id, int width, int height)
{
    ImTextureData* image = IM_NEW(ImTextureData)();
    image->Create(ImTextureFormat_RGBA32, width, height);
    image->UniqueID = id;
    for (int i = 0; i < image->GetSizeInBytes(); i++)
        image->Pixels[i] = (unsigned char)(i * 7 + id);
    ImGui::RegisterUserTexture(image);
    return image;
}

static void RemoveImage(ImTextureData* image)
{
    ImGui::UnregisterUserTexture(image);
    IM_DELETE(image);
}

static std::vector<char> DrawImages(const std::vector<ImTextureData*>& images, size_t capacity)
{
    ImGui::NewFrame();
    for (ImTextureData* image : images)
        ImGui::GetForegroundDrawList()->AddImage(image->GetTexRef(), ImVec2(10, 10), ImVec2(20, 20));
    ImGui::Render();
    const size_t size = Picture_GetSize(capacity);
    return { g_Memory.begin(), g_Memory.begin() + (Picture_Write(g_Memory.data(), capacity, &g_HasMore) == size ? size : 0) };
}

static int CountImages(const PluginPicture& picture, const std::vector<ImTextureData*>& images)
{
    int count = 0;
    for (int i = 0; i < picture.GetScene().Count; i++)
        for (const ImTextureData* image : images)
        {
            const RasterTexture& tex = picture.GetScene().Batches[i].Tex;
            count += tex.IsImage && tex.Width == image->Width && tex.Height == image->Height && memcmp(tex.Pixels, image->Pixels, image->GetSizeInBytes()) == 0;
        }
    return count;
}

static void TestImages()
{
    Start();
    PluginPicture picture = {};
    const auto send = [&](const std::vector<ImTextureData*>& images, size_t capacity)
    {
        const std::vector<char> frame = DrawImages(images, capacity);
        return !frame.empty() && picture.Read(frame.data(), frame.size()) == nullptr ? (int)frame.size() : -1;
    };
    // the font's textures have ids of their own, that start at the same number
    std::vector<ImTextureData*> images = { AddImage(0, 33, 17), AddImage(1, 2, 1024) };
    const int first = send(images, g_Memory.size());
    Check(first > 0 && CountImages(picture, images) == 2, "images arrive with all colors");
    const int second = send(images, g_Memory.size());
    Check(second > 0 && second < first - 33 * 17 * 4 && CountImages(picture, images) == 2, "and are only sent once");
    images[0]->WantDestroyNextFrame = true;
    Check(send({ images[1] }, g_Memory.size()) > 0 && images[0]->Status == ImTextureStatus_Destroyed && CountImages(picture, images) == 1, "a destroyed one is gone in the next picture");

    // 90 KB, with 20 KB for each picture
    images.push_back(AddImage(2, 150, 150));
    const std::vector<ImTextureData*> large = { images[2] };
    int pictures = 0;
    bool fits = true;
    while (fits && pictures < 20 && CountImages(picture, large) == 0)
    {
        fits &= send(large, 20000) > 0 && picture.GetScene().Count == CountImages(picture, large);
        pictures++;
    }
    Check(fits && pictures == 5, "a large one comes in pieces, and is only shown once it's complete");
    images.push_back(AddImage(3, 150, 150));
    send({ images[3] }, 20000);
    Picture_ResetTextures();
    picture.Clear();
    send({ images[3] }, g_Memory.size());
    Check(CountImages(picture, { images[3] }) == 1, "it starts again after the connection was lost in between");
    send({ images[3] }, g_Memory.size());

    images.push_back(AddImage(4, 150, 150));
    g_HasMemory = false;
    const bool goes_on = send({ images[3], images[4] }, 40000) > 0;
    g_HasMemory = true;
    Check(goes_on && picture.MissesImage() && send({ images[3], images[4] }, g_Memory.size()) > 0 && CountImages(picture, { images[3] }) == 1 && CountImages(picture, { images[4] }) == 0,
        "without memory for one, everything else is still shown");
    g_HasMemory = false;
    const bool waits = picture.FindMemoryForImage() == 0;
    g_HasMemory = true;
    // 90 KB again, now all at once
    const int shown = picture.GetScene().Count;
    const uint32_t id = picture.FindMemoryForImage();
    Check(waits && id != 0 && !picture.MissesImage() && picture.FindMemoryForImage() == 0, "it notices when there is memory again");
    Check(shown > 0 && picture.GetScene().Count == shown, "and still shows the rest until then");
    Picture_SendAgain(id);
    Check(send({ images[3], images[4] }, 40000) > 0 && g_HasMore && CountImages(picture, { images[4] }) == 0 &&
          send({ images[3], images[4] }, g_Memory.size()) > 0 && !g_HasMore && CountImages(picture, { images[3], images[4] }) == 2, "then the image comes after all");

    // not even for one row
    ImTextureData* stuck = AddImage(7, 200, 100);
    const size_t full = send({ stuck }, 0) + Picture_GetSize(0) + 100;
    Check(send({ stuck }, full) > 0 && !g_HasMore, "it doesn't ask for another picture if that wouldn't help");
    stuck->WantDestroyNextFrame = true;
    stuck->DestroyPixels();
    images.push_back(AddImage(5, 8, 8));
    g_HasMemory = false;
    const std::vector<char> last = DrawImages({ images[5] }, g_Memory.size());
    picture.Read(last.data(), last.size());
    g_HasMemory = true;
    Picture_SendAgain(picture.FindMemoryForImage());
    const std::vector<char> next = DrawImages({ images[5] }, g_Memory.size());
    Check(next == last && !picture.IsSame(next.data(), next.size()), "a picture with the same image again isn't skipped");
    picture.Read(next.data(), next.size());
    Check(CountImages(picture, { images[5] }) == 1, "and shows it");
    g_HasMemory = false;
    images.push_back(AddImage(6, 8, 8));
    send({ images[6] }, g_Memory.size());
    g_HasMemory = true;
    images[6]->WantDestroyNextFrame = true;
    images.push_back(stuck);
    Check(send({ images[3] }, g_Memory.size()) > 0 && !picture.MissesImage() && picture.FindMemoryForImage() == 0, "a destroyed one isn't missed anymore");
    for (ImTextureData* image : images)
        RemoveImage(image);
    picture.Clear();

    // 8 with 256 KB each
    images.clear();
    for (int i = 0; i < 8; i++)
        images.push_back(AddImage(i, 256, 256));
    std::vector<int> arrived;
    bool ok = true;
    while (ok && arrived.size() < 20 && (arrived.empty() || arrived.back() < 8))
    {
        ok &= send(images, 0x100000) > 0;
        arrived.push_back(CountImages(picture, images));
    }
    Check(ok && arrived == std::vector<int>({ 3, 7, 8 }), "if new images don't fit all at once, some come later");
    for (ImTextureData* image : images)
        RemoveImage(image);
    picture.Clear();

    const auto is_refused = [&](int count)
    {
        std::vector<char> bad(sizeof(PictureHeader) + count * (sizeof(PictureTexture) + 4));
        const PictureHeader header = { .TextureCount = (uint32_t)count };
        memcpy(bad.data(), &header, sizeof(header));
        for (int i = 0; i < count; i++)
        {
            const PictureTexture tex = { PictureImageBit | (i + 1), 1024, 1024, 0, 0, 1, 1 };
            memcpy(bad.data() + sizeof(header) + i * (sizeof(tex) + 4), &tex, sizeof(tex));
        }
        const bool refused = picture.Read(bad.data(), bad.size()) != nullptr;
        picture.Clear();
        return refused;
    };
    Check(!is_refused(3) && is_refused(4), "a plugin can't fill the memory with images");
    ImGui::DestroyContext();
}

static void TestBroken()
{
    Start();
    ImTextureData* image = AddImage(0, 40, 30);
    const std::vector<char> good = DrawFrame(true, image);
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
    Check(read([](H*, C*, ImDrawVert* v, ImDrawIdx*, T*) { v->uv.x = 4.5f; }, all) &&
          read([](H*, C*, ImDrawVert* v, ImDrawIdx*, T*) { v->uv.y = NAN; }, all), "a position far outside of the texture");
    Check(!read([](H*, C*, ImDrawVert* v, ImDrawIdx*, T*) { v->uv.x = 1.0000001f; v[1].uv.y = -0.5f; }, all), "but a bit is fine, images can be rounded or go on at their edges");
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
    RemoveImage(image);
    ImGui::DestroyContext();
}

static void TestMarks()
{
    Start();
    PluginPicture picture = {};
    const auto draw = [&](bool has_menu, bool marks)
    {
        ImGui::NewFrame();
        const auto add = [](const char* name, float x)
        {
            ImGui::SetNextWindowPos(ImVec2(x, 100));
            ImGui::Begin(name);
            ImGui::Text("some text");
            ImGui::End();
            // imgui would add this to the last command, even if a new one was started
            ImDrawList* list = ImGui::GetForegroundDrawList();
            list->PushClipRectFullScreen();
            list->AddRectFilled(ImVec2(x, 10), ImVec2(x + 20, 30), IM_COL32_WHITE);
            list->PopClipRect();
        };
        add("hud", 100);
        if (marks)
            Picture_EndHud();
        if (has_menu)
            add("menu", 600);
        ImGui::Render();
        const size_t size = Picture_GetSize(g_Memory.size());
        return Picture_Write(g_Memory.data(), g_Memory.size()) == size && picture.Read(g_Memory.data(), size) == nullptr;
    };
    // everything of the menu is on the right
    const auto count = [&](uint8_t layer)
    {
        int count = 0;
        for (int i = 0; i < picture.GetScene().Count; i++)
        {
            const RasterBatch& batch = picture.GetScene().Batches[i];
            const bool is_menu = batch.Vtx[batch.Idx[0]].pos.x >= 600;
            if (batch.Layer != layer)
                continue;
            if (is_menu != (layer == PictureLayer_Menu))
                return -1;
            count++;
        }
        return count;
    };
    bool ok = true;
    // the first one also has the font, and imgui doesn't show the windows yet
    for (const int least : { 1, 2, 2 })
        ok &= draw(true, true) && picture.HasMarks() && count(PictureLayer_Hud) >= least && count(PictureLayer_Menu) >= least;
    Check(ok, "it's known what is from the menu and what from the hud, also in the same draw list");
    Check(draw(true, false) && !picture.HasMarks() && draw(false, false) && !picture.HasMarks(), "pictures without that still work");
    Check(draw(false, true) && picture.HasMarks() && count(PictureLayer_Hud) >= 2 && count(PictureLayer_Menu) == 0, "with only the hud, nothing is from the menu");
    const RasterTexture font = picture.GetScene().Batches[0].Tex;
    const bool had_it = picture.HasTexture(font);
    picture.Clear();
    Check(had_it && !picture.HasTexture(font), "a texture that is gone is noticed");
    ImGui::DestroyContext();
}

int main()
{
    TestTextures();
    TestMarks();
    TestImages();
    TestBroken();
    return CheckResult();
}
