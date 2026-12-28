// shows a picture from a file

#include "../common/picture.h"
#include "nx2-imgui/theme.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include <algorithm>

// png, jpeg and other formats that stb_image knows. false if it can't be read
static bool LoadPicture(App& app, const char* path, Picture* out)
{
    int width, height;
    stbi_uc* pixels = stbi_load(path, &width, &height, nullptr, 4);
    if (pixels == nullptr)
        return false;
    out->Create(app, pixels, width, height);
    stbi_image_free(pixels);
    return true;
}

static void DrawPicture(const Picture& picture)
{
    static constexpr float width = 480, max_zoom = 15; // the duck has 32 pixels
    static float zoom = 12;
    static bool is_smooth;
    ImGui::SetNextWindowPos(ImVec2(40, 40), ImGuiCond_Once);
    Theme::BeginWindow("Image");
    Theme::Settings rows(width);
    rows.Slider("Zoom", &zoom, 1, max_zoom, "%4.1f");
    rows.Switch("Smooth", &is_smooth);

    // smooth is the default. this is for everything that is drawn until it's changed back
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
    if (!is_smooth)
        list->AddCallback(platform.DrawCallback_SetSamplerNearest, nullptr);
    // always with the same space around it, or the window would change its size with it
    const ImVec2 start = ImGui::GetCursorPos(), size(picture.Width * zoom, picture.Height * zoom);
    ImGui::SetCursorPos(ImVec2(start.x + std::max(0.0f, (width - size.x) / 2), start.y + std::max(0.0f, (width - size.y) / 2)));
    ImGui::Image(picture.Id, size);
    ImGui::SetCursorPos(start);
    ImGui::Dummy(ImVec2(width, width));
    if (!is_smooth)
        list->AddCallback(platform.DrawCallback_SetSamplerLinear, nullptr);
    Theme::EndWindow();
}

int main(int, char**)
{
    App app;
    app.Create();
    App::Check(romfsInit()); // the files in the romfs folder. sdmc:/ works without it

    Picture picture;
    const bool is_loaded = LoadPicture(app, "romfs:/duck.png", &picture);
    while (app.BeginFrame())
    {
        if (is_loaded)
            DrawPicture(picture);
        else
        {
            ImGui::SetNextWindowPos(ImVec2(40, 40), ImGuiCond_Once);
            Theme::BeginWindow("Image");
            Theme::AlignFirstText();
            Theme::TextColored(Theme::ErrorColor, "Can't read the picture: %s", stbi_failure_reason());
            Theme::EndWindow();
        }
        app.EndFrame();
    }

    romfsExit();
    app.Destroy(); // the picture is freed after this, when the gpu doesn't use it anymore
    return 0;
}
