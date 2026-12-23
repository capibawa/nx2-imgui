#pragma once
#include <drako3d.hpp>
#include <switch.h>
#include <algorithm>
#include <array>

static constexpr uint32_t ImageCount = 3;

struct Swapchain
{
    dk::UniqueMemBlock  Mem;
    dk::Image           Images[ImageCount];
    dk::UniqueSwapchain Handle;
    u32                 Width = 0, Height = 0;

    void Create(dk::Device device, NWindow* window, u32 width, u32 height)
    {
        dk::ImageLayout layout;
        dk::ImageLayoutMaker{device}
            .setFlags(DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_HwCompression)
            .setFormat(DkImageFormat_RGBA8_Unorm)
            .setDimensions(width, height)
            .initialize(layout);
        const uint32_t align = std::max(layout.getAlignment(), (uint32_t)DK_MEMBLOCK_ALIGNMENT);
        const uint32_t size = ((uint32_t)layout.getSize() + align - 1) & ~(align - 1);
        Mem = dk::MemBlockMaker{device, size * ImageCount}.setFlags(DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image).create();
        std::array<DkImage const*, ImageCount> images;
        for (uint32_t i = 0; i < ImageCount; i++)
        {
            Images[i].initialize(layout, Mem, i * size);
            images[i] = &Images[i];
        }
        Handle = dk::SwapchainMaker{device, window, images}.create();
        Width = width;
        Height = height;
    }

    void Destroy(dk::Queue queue)
    {
        queue.waitIdle();
        Handle = nullptr;
        Mem = nullptr;
    }
};
