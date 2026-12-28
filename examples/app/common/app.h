// sets up drako3d, imgui and its backends, and shows a picture for each frame
#pragma once
#include "fonts.h"
#include "imgui.h"
#include "imgui_impl_drako3d.h"
#include "imgui_impl_ounce.h"
#include "swapchain.h"

struct App
{
    static constexpr uint32_t FramesInFlight = 2;
    static constexpr uint32_t CmdSliceSize = 256 * 1024;

    PadState           Pad;
    NWindow*           Window;
    dk::UniqueDevice   Device;
    dk::UniqueQueue    Queue;
    dk::UniqueMemBlock CmdMem;
    dk::UniqueCmdBuf   CmdBuf;
    dk::Fence          Fences[FramesInFlight];
    uint32_t           Slice = 0;
    Swapchain          Chain;
    bool               PlusCloses = true;

    static void Check(Result rc)
    {
        if (R_FAILED(rc))
            diagAbortWithResult(rc);
    }

    void Create()
    {
        Window = nwindowGetDefault();
        nwindowSetModeDimensions(Window, 0, 0, 0, 0); // defaults
        nwindowSetFrameRates(Window, 0, 0, true);     // up to 120 hz

        padConfigureInput(1, HidNpadStyleSet_NpadStandard);
        padInitializeDefault(&Pad);

        Device = dk::DeviceMaker{}.create();
        Queue = dk::QueueMaker{Device}.setFlags(DkQueueFlags_Graphics).create();
        CmdMem = dk::MemBlockMaker{Device, CmdSliceSize * FramesInFlight}
            .setFlags(DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached).create();
        CmdBuf = dk::CmdBufMaker{Device}.create();

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::StyleColorsDark();
        ImGui::GetStyle().Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.6f); // the default makes what is behind a dialog lighter
        ImGui::GetStyle().FontSizeBase = 20; // the default is too small for a 1280x720 screen

        ImGui_ImplOunce_InitInfo ounce_info = {};
        ounce_info.Window = Window;
        ounce_info.Pad = &Pad;
        ounce_info.EnableJoyConMouse = true;
        ounce_info.EnableSoftwareKeyboard = true;
        Check(ImGui_ImplOunce_Init(&ounce_info));
        Check(AddFonts());

        ImGui_ImplDrako3d_InitInfo dk_info = {};
        dk_info.Device = Device;
        dk_info.Queue = Queue;
        dk_info.FramesInFlight = FramesInFlight;
        ImGui_ImplDrako3d_Init(&dk_info);
    }

    dk::UniqueMemBlock CreateMem(uint32_t size, uint32_t flags)
    {
        size = (size + DK_MEMBLOCK_ALIGNMENT - 1) & ~(DK_MEMBLOCK_ALIGNMENT - 1);
        return dk::MemBlockMaker{Device, size}.setFlags(flags).create();
    }

    // false when the app should close, also after pressing + if PlusCloses is set. call EndFrame() if it's true
    bool BeginFrame()
    {
        if (!appletMainLoop())
            return false;
        padUpdate(&Pad);
        if (PlusCloses && padGetButtonsDown(&Pad) & HidNpadButton_Plus)
            return false;

        Check(ImGui_ImplOunce_NewFrame());

        // the size changes when docking
        u32 width, height;
        Check(nwindowGetDimensions(Window, &width, &height));
        if (width != Chain.Width || height != Chain.Height)
        {
            Chain.Destroy(Queue);
            Chain.Create(Device, Window, width, height);
        }

        ImGui_ImplDrako3d_NewFrame();
        ImGui::NewFrame();
        return true;
    }

    void EndFrame() { EndFrame([] {}); }

    // draw is for what is below imgui's windows
    template<typename F> void EndFrame(F&& draw)
    {
        ImGui::Render();

        CmdBuf.clear();
        Fences[Slice].wait();
        CmdBuf.addMemory(CmdMem, Slice * CmdSliceSize, CmdSliceSize);

        const int slot = Queue.acquireImage(Chain.Handle);
        dk::ImageView target{Chain.Images[slot]};
        CmdBuf.bindRenderTargets(&target);
        CmdBuf.setScissors(0, DkScissor{ 0, 0, Chain.Width, Chain.Height });
        CmdBuf.clearColor(0, DkColorMask_RGBA, 0.1f, 0.1f, 0.1f, 1.0f);
        draw();
        ImGui_ImplDrako3d_RenderDrawData(ImGui::GetDrawData(), CmdBuf);
        CmdBuf.signalFence(Fences[Slice]);
        Slice = (Slice + 1) % FramesInFlight;

        Queue.submitCommands(CmdBuf.finishList());
        Queue.presentImage(Chain.Handle, slot);
    }

    void Destroy()
    {
        ImGui_ImplDrako3d_Shutdown(); // waits for the gpu
        ImGui_ImplOunce_Shutdown();
        ImGui::DestroyContext();
        Chain.Destroy(Queue);
    }
};
