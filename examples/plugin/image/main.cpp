// shows a picture in the menu

#include "imgui.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"
#include <stdlib.h>

// a plugin has no romfs, so the file is in its code
static constexpr unsigned char DuckPng[] =
{
#embed "../../app/image/romfs/duck.png"
};

static constexpr int Zoom = 12;
static ImTextureData* g_Duck;

// images are always smooth. this keeps the pixels of a small one sharp
static ImTextureData* CreateEnlarged(const ImU32* pixels, int width, int height)
{
    const int new_width = width * Zoom, new_height = height * Zoom;
    // new and std::vector would stop the plugin if there isn't enough memory
    ImU32* enlarged = (ImU32*)malloc((size_t)new_width * new_height * 4);
    if (enlarged == nullptr)
    {
        Overlay_Log("there isn't enough memory for the picture");
        return nullptr;
    }
    for (int y = 0; y < new_height; y++)
        for (int x = 0; x < new_width; x++)
            enlarged[y * new_width + x] = pixels[y / Zoom * width + x / Zoom];
    ImTextureData* image = Overlay_CreateImage(enlarged, new_width, new_height);
    free(enlarged);
    return image;
}

static void OpenMenu()
{
    int width, height;
    stbi_uc* pixels = stbi_load_from_memory(DuckPng, sizeof(DuckPng), &width, &height, nullptr, 4);
    if (pixels == nullptr)
        return Overlay_Log("can't read the picture: %s", stbi_failure_reason());
    g_Duck = CreateEnlarged((const ImU32*)pixels, width, height);
    stbi_image_free(pixels);
}

// it only needs memory while the menu is open
static void CloseMenu()
{
    Overlay_DestroyImage(g_Duck);
    g_Duck = nullptr;
}

static void DrawMenu()
{
    static constexpr float width = 480, max_size = 256; // 384 pixels on the screen, as many as the image has
    static int size = 100, opacity = 100;
    Theme::BeginWindow("Image");
    Theme::Settings rows(width);
    rows.Slider("Size", &size, 50, 100, "%d%%");
    rows.Slider("Opacity", &opacity, 0, 100, "%d%%");
    if (g_Duck != nullptr)
    {
        const float shown = max_size * size / 100;
        const ImVec2 start = ImGui::GetCursorPos();
        ImGui::SetCursorPos(ImVec2(start.x + (width - shown) / 2, start.y + (max_size - shown) / 2));
        ImGui::ImageWithBg(g_Duck->GetTexRef(), ImVec2(shown, shown), ImVec2(0, 0), ImVec2(1, 1), ImVec4(0, 0, 0, 0), ImVec4(1, 1, 1, opacity / 100.0f));
        ImGui::SetCursorPos(start);
        ImGui::Dummy(ImVec2(width, max_size));
    }
    else
        Theme::Message("Can't show the picture", width, "See /logs/nx2-imgui-image.log", Theme::ErrorColor);
    if (Theme::IsBackPressed())
        Overlay_GoBack();
    Theme::EndWindow();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-image";
    info.Title = "Image";
    info.OnDrawMenu = DrawMenu;
    info.OnOpenMenu = OpenMenu;
    info.OnCloseMenu = CloseMenu;
    return Overlay_Run(info);
}
