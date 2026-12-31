#include "image.h"
#include "../common/picture.h"
#include "../common/raster.h"
#include "../common/ui.h"
#include "heap.h"
#include "imgui_internal.h"
#include "nx2-imgui/overlay.h"
#include <string.h>

static ImVector<ImTextureData*> g_Images; // also destroyed ones, until the overlay knows

static constexpr char NoMemory[] = "there isn't enough memory";

// returns why there can't be another one, or null
static const char* FindProblem(int width, int height)
{
    if (width < 2 || height < 2 || width > RasterMaxTextureSize || height > RasterMaxTextureSize)
        return "each side must have 2 to 1024 pixels";
    const size_t size = (size_t)width * height * 4;
    if (size > PictureMaxImageSize)
        return "the limit is 262144 pixels, like 512x512";
    size_t all = size;
    int count = 1;
    for (const ImTextureData* image : g_Images)
    {
        all += image->Pixels != nullptr ? image->GetSizeInBytes() : 0;
        count += !image->WantDestroyNextFrame;
    }
    if (count > PictureMaxImages || g_Images.Size >= 2 * PictureMaxImages)
        return "there are too many images";
    if (all > PictureMaxImagesSize)
        return "all images together would need more than 2 MB";
    // imgui stops the plugin if there is none left for what it draws next
    return Heap_HasRoom(size + ImGuiOpenSize) ? nullptr : NoMemory;
}

static ImTextureData* LogProblem(int width, int height, const char* problem)
{
    Overlay_Log("can't create an image with %dx%d pixels, %s", width, height, problem);
    return nullptr;
}

ImTextureData* Overlay_CreateImage(const void* pixels, int width, int height)
{
    if (const char* problem = FindProblem(width, height))
        return LogProblem(width, height, problem);
    // OnStart can be called before anything is drawn
    if (ImGui::GetCurrentContext() == nullptr)
        Ui_Init();
    static int last_id;
    // what is free can be in several parts. ImTextureData::Create would stop the plugin then
    const size_t size = (size_t)width * height * 4;
    unsigned char* copy = (unsigned char*)ImGui::MemAlloc(size);
    if (copy == nullptr)
        return LogProblem(width, height, NoMemory);
    memcpy(copy, pixels, size);
    ImTextureData* image = IM_NEW(ImTextureData)();
    image->Status = ImTextureStatus_WantCreate;
    image->Format = ImTextureFormat_RGBA32;
    image->Width = width;
    image->Height = height;
    image->BytesPerPixel = 4;
    image->Pixels = copy;
    image->UseColors = true;
    image->UniqueID = ++last_id;
    ImGui::RegisterUserTexture(image);
    g_Images.push_back(image);
    return image;
}

void Overlay_DestroyImage(ImTextureData* image)
{
    if (image == nullptr)
        return;
    image->WantDestroyNextFrame = true;
    // the overlay has a copy, or can't show it yet
    image->DestroyPixels();
}

void Images_FreeDestroyed()
{
    for (int i = g_Images.Size - 1; i >= 0; i--)
    {
        ImTextureData* image = g_Images[i];
        // the overlay still has to know if it got any of it
        if (!image->WantDestroyNextFrame || image->TexID != ImTextureID_Invalid)
            continue;
        ImGui::GetPlatformIO().Textures.find_erase(image);
        ImGui::UnregisterUserTexture(image);
        IM_DELETE(image);
        g_Images.erase(&g_Images[i]);
    }
}
