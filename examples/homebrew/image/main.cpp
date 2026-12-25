// shows a picture from a file

#include "../common/app.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

struct Picture
{
    dk::UniqueMemBlock Mem;
    dk::Image          Image;
    ImTextureID        Id;
    int                Width, Height;
};

// png, jpeg and other formats that stb_image knows. false if it can't be read
static bool LoadPicture(App& app, const char* path, Picture* out)
{
    stbi_uc* pixels = stbi_load(path, &out->Width, &out->Height, nullptr, 4);
    if (pixels == nullptr)
        return false;
    const uint32_t width = out->Width, height = out->Height, size = width * height * 4;

    // the gpu wants the pixels in an order of its own, so it copies them from a buffer
    dk::UniqueMemBlock buffer = app.CreateMem(size, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
    memcpy(buffer.getCpuAddr(), pixels, size);
    stbi_image_free(pixels);

    dk::ImageLayout layout;
    dk::ImageLayoutMaker{app.Device}
        .setFormat(DkImageFormat_RGBA8_Unorm)
        .setDimensions(width, height)
        .initialize(layout);
    out->Mem = app.CreateMem(layout.getSize(), DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
    out->Image.initialize(layout, out->Mem, 0);
    const dk::ImageView view{out->Image};

    dk::UniqueMemBlock cmd_mem = app.CreateMem(DK_MEMBLOCK_ALIGNMENT, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
    dk::UniqueCmdBuf cmdbuf = dk::CmdBufMaker{app.Device}.create();
    cmdbuf.addMemory(cmd_mem, 0, cmd_mem.getSize());
    cmdbuf.copyBufferToImage({ buffer.getGpuAddr(), 0, 0 }, view, { 0, 0, 0, width, height, 1 });
    cmdbuf.barrier(DkBarrier_Full, DkInvalidateFlags_Image);
    app.Queue.submitCommands(cmdbuf.finishList());
    app.Queue.waitIdle(); // the buffers are gone after this

    out->Id = ImGui_ImplDrako3d_AddTexture(&view);
    return true;
}

static void DrawPicture(const Picture& picture)
{
    static float zoom = 12;
    static bool is_smooth;
    ImGui::Begin("Picture", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::SliderFloat("Zoom", &zoom, 1, 16, "%.1f");
    ImGui::Checkbox("Smooth", &is_smooth);

    // smooth is the default. this is for everything that is drawn until it's changed back
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
    if (!is_smooth)
        list->AddCallback(platform.DrawCallback_SetSamplerNearest, nullptr);
    ImGui::Image(picture.Id, ImVec2(picture.Width * zoom, picture.Height * zoom));
    if (!is_smooth)
        list->AddCallback(platform.DrawCallback_SetSamplerLinear, nullptr);
    ImGui::End();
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
            ImGui::Text("Can't read the picture: %s", stbi_failure_reason());
        app.EndFrame();
    }

    romfsExit();
    app.Destroy(); // the picture is freed after this, when the gpu doesn't use it anymore
    return 0;
}
