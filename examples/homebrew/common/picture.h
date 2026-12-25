// a picture on the gpu, for ImGui::Image
#pragma once
#include "app.h"

struct Picture
{
    dk::UniqueMemBlock Mem;
    dk::Image          Image;
    ImTextureID        Id;
    int                Width, Height;

    // pixels are red, green, blue and alpha, with 8 bits each
    void Create(App& app, const void* pixels, int width, int height)
    {
        Width = width;
        Height = height;
        const uint32_t size = width * height * 4;

        // the gpu wants the pixels in an order of its own, so it copies them from a buffer
        dk::UniqueMemBlock buffer = app.CreateMem(size, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
        memcpy(buffer.getCpuAddr(), pixels, size);

        dk::ImageLayout layout;
        dk::ImageLayoutMaker{app.Device}
            .setFormat(DkImageFormat_RGBA8_Unorm)
            .setDimensions(width, height)
            .initialize(layout);
        Mem = app.CreateMem(layout.getSize(), DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
        Image.initialize(layout, Mem, 0);
        const dk::ImageView view{Image};

        dk::UniqueMemBlock cmd_mem = app.CreateMem(DK_MEMBLOCK_ALIGNMENT, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
        dk::UniqueCmdBuf cmdbuf = dk::CmdBufMaker{app.Device}.create();
        cmdbuf.addMemory(cmd_mem, 0, cmd_mem.getSize());
        cmdbuf.copyBufferToImage({ buffer.getGpuAddr(), 0, 0 }, view, { 0, 0, 0, (uint32_t)width, (uint32_t)height, 1 });
        cmdbuf.barrier(DkBarrier_Full, DkInvalidateFlags_Image);
        app.Queue.submitCommands(cmdbuf.finishList());
        app.Queue.waitIdle(); // the buffers are gone after this

        Id = ImGui_ImplDrako3d_AddTexture(&view);
    }

    // not between BeginFrame and EndFrame if it was already drawn in this frame
    void Destroy(App& app)
    {
        app.Queue.waitIdle();
        ImGui_ImplDrako3d_RemoveTexture(Id);
        Mem = nullptr;
    }
};
