// dear imgui demo

#include "imgui.h"
#include "imgui_impl_drako3d.h"
#include "imgui_impl_ounce.h"
#include "swapchain.h"

static constexpr uint32_t FramesInFlight = 2;
static constexpr uint32_t CmdSliceSize = 256 * 1024;

// imgui's font with the system fonts for characters that it doesn't have, and those as a font of their own.
// the plugin demo has the same
static Result AddFonts()
{
    static constexpr ImWchar symbols[] = { 0x2000, 0xFFFF, 0 }, wrong[] = { u'Ó', u'Ó', 0 };
    ImFontAtlas* fonts = ImGui::GetIO().Fonts;
    ImFontConfig config;
    config.SizePixels = 20.0f;
    config.PixelSnapH = true;
    config.GlyphExcludeRanges = wrong; // imgui's doesn't have the accent
    ImFont* imgui_font = fonts->AddFontDefaultVector(&config);
    const Result rc = ImGui_ImplOunce_AddSharedFonts(18.0f);
    if (R_FAILED(rc))
        return rc;
    const ImFont* shared_font = fonts->Fonts.back();
    config.FontDataOwnedByAtlas = false;
    config.MergeMode = true;
    config.DstFont = imgui_font;
    // the system's letters are larger than imgui's and a bit higher, so that a small ś looks like a capital one
    ImFontConfig letters = config;
    letters.GlyphExcludeRanges = symbols;
    letters.ExtraSizeScale = 0.8f;
    letters.GlyphOffset = imgui_font->Sources[0]->GlyphOffset;
    const ImFontConfig* standard = shared_font->Sources[0];
    fonts->AddFontFromMemoryTTF(standard->FontData, standard->FontDataSize, letters.SizePixels, &letters);
    config.SizePixels = 0.0f;
    config.GlyphExcludeRanges = nullptr;
    for (int i = 0; i < shared_font->Sources.Size; i++)
    {
        const ImFontConfig* source = shared_font->Sources[i];
        fonts->AddFontFromMemoryTTF(source->FontData, source->FontDataSize, 0.0f, &config);
    }
    return 0;
}

int main(int, char**)
{
    NWindow* window = nwindowGetDefault();
    nwindowSetModeDimensions(window, 0, 0, 0, 0); // defaults
    nwindowSetFrameRates(window, 0, 0, true);     // up to 120 hz

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    dk::UniqueDevice device = dk::DeviceMaker{}.create();
    dk::UniqueQueue queue = dk::QueueMaker{device}.setFlags(DkQueueFlags_Graphics).create();
    dk::UniqueMemBlock cmd_mem = dk::MemBlockMaker{device, CmdSliceSize * FramesInFlight}
        .setFlags(DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached).create();
    dk::UniqueCmdBuf cmdbuf = dk::CmdBufMaker{device}.create();
    dk::Fence cmd_fences[FramesInFlight];
    uint32_t cmd_slice = 0;
    Swapchain swapchain;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::StyleColorsDark();

    ImGui_ImplOunce_InitInfo ounce_info = {};
    ounce_info.Window = window;
    ounce_info.Pad = &pad;
    ounce_info.EnableJoyConMouse = true;
    ounce_info.EnableSoftwareKeyboard = true;
    Result rc = ImGui_ImplOunce_Init(&ounce_info);
    if (R_SUCCEEDED(rc))
        rc = AddFonts();
    if (R_FAILED(rc))
        diagAbortWithResult(rc);

    ImGui_ImplDrako3d_InitInfo dk_info = {};
    dk_info.Device = device;
    dk_info.Queue = queue;
    dk_info.FramesInFlight = FramesInFlight;
    ImGui_ImplDrako3d_Init(&dk_info);

    while (appletMainLoop())
    {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
            break;

        rc = ImGui_ImplOunce_NewFrame();
        if (R_FAILED(rc))
            diagAbortWithResult(rc);

        // the size changes when docking
        u32 width, height;
        rc = nwindowGetDimensions(window, &width, &height);
        if (R_FAILED(rc))
            diagAbortWithResult(rc);
        if (width != swapchain.Width || height != swapchain.Height)
        {
            swapchain.Destroy(queue);
            swapchain.Create(device, window, width, height);
        }

        ImGui_ImplDrako3d_NewFrame();
        ImGui::NewFrame();
        ImGui::ShowDemoWindow();
        ImGui::Render();

        cmdbuf.clear();
        cmd_fences[cmd_slice].wait();
        cmdbuf.addMemory(cmd_mem, cmd_slice * CmdSliceSize, CmdSliceSize);

        const int slot = queue.acquireImage(swapchain.Handle);
        dk::ImageView target{swapchain.Images[slot]};
        cmdbuf.bindRenderTargets(&target);
        cmdbuf.setScissors(0, DkScissor{ 0, 0, swapchain.Width, swapchain.Height });
        cmdbuf.clearColor(0, DkColorMask_RGBA, 0.1f, 0.1f, 0.1f, 1.0f);
        ImGui_ImplDrako3d_RenderDrawData(ImGui::GetDrawData(), cmdbuf);
        cmdbuf.signalFence(cmd_fences[cmd_slice]);
        cmd_slice = (cmd_slice + 1) % FramesInFlight;

        queue.submitCommands(cmdbuf.finishList());
        queue.presentImage(swapchain.Handle, slot);
    }

    ImGui_ImplDrako3d_Shutdown();
    ImGui_ImplOunce_Shutdown();
    ImGui::DestroyContext();
    swapchain.Destroy(queue);
    return 0;
}
