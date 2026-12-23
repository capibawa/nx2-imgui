// dear imgui renderer backend for drako3d (switch 2)

#include "imgui.h"
#ifndef IMGUI_DISABLE
#include "imgui_impl_drako3d.h"
#include "imgui_internal.h"
#include "imgui_impl_drako3d_shaders.h"
#include <drako3d.hpp>
#include <switch.h>
#include <string.h>

#if IMGUI_VERSION_NUM < 19310
#error "dear imgui 1.93.1 or later is required"
#endif

namespace
{
constexpr uint32_t SamplerCount = 2; // linear, nearest
constexpr uint32_t DescriptorSize = sizeof(DkImageDescriptor);
constexpr uint32_t BufferFlags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;

struct Texture
{
    dk::MemBlock        Mem;
    dk::Image           Image;
    uint32_t            Slot;
};

struct PendingDescriptor
{
    uint32_t            Slot;
    dk::ImageDescriptor Descriptor;
};

// freed when the gpu is done with it
struct Frame
{
    dk::Fence               Fence; // must not move, command lists point to it
    dk::UniqueMemBlock      Vtx, Idx;
    ImVector<DkMemBlock>    RetiredMem;
    ImVector<uint32_t>      RetiredSlots;
};

struct Data
{
    ImGui_ImplDrako3d_InitInfo  Info = {};
    dk::UniqueMemBlock          CodeMem;
    dk::Shader                  VertShader, FragShader;
    dk::UniqueMemBlock          StaticMem; // uniforms, samplers, image descriptors
    DkGpuAddr                   UniformAddr = 0, SamplerSetAddr = 0, ImageSetAddr = 0;
    ImVector<uint32_t>          FreeSlots;
    ImVector<PendingDescriptor> Pending;
    Frame*                      Frames = nullptr;
    uint32_t                    FrameIndex = 0;
};
}

static Data* GetBackendData()
{
    return ImGui::GetCurrentContext() ? (Data*)ImGui::GetIO().BackendRendererUserData : nullptr;
}

static constexpr DkVtxBufferState VtxLayout = { sizeof(ImDrawVert), 0 };
static constexpr DkVtxAttribState VtxAttribs[] =
{
    { .offset = offsetof(ImDrawVert, pos), .size = DkVtxAttribSize_2x32, .type = DkVtxAttribType_Float },
    { .offset = offsetof(ImDrawVert, uv),  .size = DkVtxAttribSize_2x32, .type = DkVtxAttribType_Float },
    { .offset = offsetof(ImDrawVert, col), .size = DkVtxAttribSize_4x8,  .type = DkVtxAttribType_Unorm },
};

static constexpr uint32_t AlignUp(uint32_t v, uint32_t a) { return (v + a - 1) & ~(a - 1); }

// drako3d aborts if this fails
static dk::MemBlock CreateMem(Data* bd, uint32_t size, uint32_t flags)
{
    return dk::MemBlockMaker{bd->Info.Device, AlignUp(size, DK_MEMBLOCK_ALIGNMENT)}.setFlags(flags).create();
}

static void CreateShaders(Data* bd)
{
    const uint32_t frag_offset = AlignUp(sizeof(imgui_vsh_dksh), DK_SHADER_CODE_ALIGNMENT);
    const uint32_t code_size = frag_offset + sizeof(imgui_fsh_dksh) + DK_SHADER_CODE_UNUSABLE_SIZE;
    bd->CodeMem = CreateMem(bd, code_size, BufferFlags | DkMemBlockFlags_Code);
    char* code = (char*)bd->CodeMem.getCpuAddr();
    memcpy(code, imgui_vsh_dksh, sizeof(imgui_vsh_dksh));
    memcpy(code + frag_offset, imgui_fsh_dksh, sizeof(imgui_fsh_dksh));
    dk::ShaderMaker{bd->CodeMem, 0}.initialize(bd->VertShader);
    dk::ShaderMaker{bd->CodeMem, frag_offset}.initialize(bd->FragShader);
}

static void CreateDescriptorSets(Data* bd)
{
    const uint32_t sampler_offset = DK_UNIFORM_BUF_ALIGNMENT;
    const uint32_t image_offset = sampler_offset + SamplerCount * DescriptorSize;
    bd->StaticMem = CreateMem(bd, image_offset + (bd->Info.MaxTextures + 1) * DescriptorSize, BufferFlags | DkMemBlockFlags_ZeroFillInit);
    bd->UniformAddr = bd->StaticMem.getGpuAddr();
    bd->SamplerSetAddr = bd->UniformAddr + sampler_offset;
    bd->ImageSetAddr = bd->UniformAddr + image_offset;

    dk::SamplerDescriptor samplers[SamplerCount];
    const DkFilter filters[SamplerCount] = { DkFilter_Linear, DkFilter_Nearest };
    for (uint32_t i = 0; i < SamplerCount; i++)
        samplers[i].initialize(dk::Sampler{}.setFilter(filters[i], filters[i])
            .setWrapMode(DkWrapMode_ClampToEdge, DkWrapMode_ClampToEdge, DkWrapMode_ClampToEdge));
    memcpy((char*)bd->StaticMem.getCpuAddr() + sampler_offset, samplers, sizeof(samplers));

    // slot 0 would be ImTextureID_Invalid
    for (uint32_t slot = bd->Info.MaxTextures; slot > 0; slot--)
        bd->FreeSlots.push_back(slot);
}

static uint32_t AllocSlot(Data* bd, const DkImageView* view)
{
    IM_ASSERT(bd->FreeSlots.Size > 0 && "Raise ImGui_ImplDrako3d_InitInfo::MaxTextures");
    if (bd->FreeSlots.Size == 0)
        diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_OutOfMemory));
    PendingDescriptor pending;
    pending.Slot = bd->FreeSlots.back();
    bd->FreeSlots.pop_back();
    dkImageDescriptorInitialize(&pending.Descriptor, view, false, false);
    bd->Pending.push_back(pending);
    return pending.Slot;
}

static void RetireSlot(Data* bd, uint32_t slot)
{
    for (int i = 0; i < bd->Pending.Size; i++)
        if (bd->Pending[i].Slot == slot)
            bd->Pending.erase(bd->Pending.Data + i--);
    bd->Frames[bd->FrameIndex].RetiredSlots.push_back(slot);
}

static void ReleaseRetired(Data* bd, Frame* frame)
{
    for (DkMemBlock mem : frame->RetiredMem)
        dkMemBlockDestroy(mem);
    for (uint32_t slot : frame->RetiredSlots)
        bd->FreeSlots.push_back(slot);
    frame->RetiredMem.resize(0);
    frame->RetiredSlots.resize(0);
}

static void DestroyTexture(Data* bd, Frame* frame, ImTextureData* tex)
{
    if (Texture* backend_tex = (Texture*)tex->BackendUserData)
    {
        RetireSlot(bd, backend_tex->Slot);
        frame->RetiredMem.push_back(backend_tex->Mem);
        IM_DELETE(backend_tex);
    }
    tex->BackendUserData = nullptr;
    tex->SetTexID(ImTextureID_Invalid);
    tex->SetStatus(ImTextureStatus_Destroyed);
}

// returns true if it recorded an upload
static bool UpdateTexture(Data* bd, Frame* frame, dk::CmdBuf cmdbuf, ImTextureData* tex)
{
    if (tex->Status == ImTextureStatus_WantDestroy)
    {
        // this frame can still draw it
        if (tex->UnusedFrames > 0)
            DestroyTexture(bd, frame, tex);
        return false;
    }
    if (tex->Status != ImTextureStatus_WantCreate && tex->Status != ImTextureStatus_WantUpdates)
        return false;

    IM_ASSERT(tex->Format == ImTextureFormat_RGBA32);
    ImTextureRect rect = tex->UpdateRect;
    if (tex->Status == ImTextureStatus_WantCreate)
    {
        IM_ASSERT(tex->TexID == ImTextureID_Invalid && tex->BackendUserData == nullptr);
        dk::ImageLayout layout;
        dk::ImageLayoutMaker{bd->Info.Device}
            .setFormat(DkImageFormat_RGBA8_Unorm)
            .setDimensions(tex->Width, tex->Height)
            .initialize(layout);
        Texture* backend_tex = IM_NEW(Texture)();
        IM_ASSERT(layout.getAlignment() <= DK_MEMBLOCK_ALIGNMENT);
        backend_tex->Mem = CreateMem(bd, (uint32_t)layout.getSize(), DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
        backend_tex->Image.initialize(layout, backend_tex->Mem, 0);
        const dk::ImageView view{backend_tex->Image};
        backend_tex->Slot = AllocSlot(bd, &view);
        tex->BackendUserData = backend_tex;
        tex->SetTexID((ImTextureID)backend_tex->Slot);
        rect.x = rect.y = 0;
        rect.w = (unsigned short)tex->Width;
        rect.h = (unsigned short)tex->Height;
    }

    const uint32_t pitch = rect.w * tex->BytesPerPixel;
    dk::MemBlock staging = CreateMem(bd, pitch * rect.h, BufferFlags);
    for (int y = 0; y < rect.h; y++)
        memcpy((char*)staging.getCpuAddr() + pitch * y, tex->GetPixelsAt(rect.x, rect.y + y), pitch);
    frame->RetiredMem.push_back(staging);

    const dk::ImageView view{((Texture*)tex->BackendUserData)->Image};
    cmdbuf.copyBufferToImage({ staging.getGpuAddr(), 0, 0 }, view, { rect.x, rect.y, 0, rect.w, rect.h, 1 });
    tex->SetStatus(ImTextureStatus_OK);
    return true;
}

static dk::MemBlock ReserveBuffer(Data* bd, dk::UniqueMemBlock& mem, size_t size)
{
    if (!mem || mem.getSize() < size)
    {
        mem = nullptr;
        mem = CreateMem(bd, (uint32_t)(size + size / 2), BufferFlags);
    }
    return mem;
}

static void BindPipeline(Data* bd, dk::CmdBuf cmdbuf)
{
    cmdbuf.bindVtxBufferState(VtxLayout);
    cmdbuf.bindVtxAttribState({ IM_ARRAYSIZE(VtxAttribs), VtxAttribs });
    cmdbuf.setPrimitiveRestart(false, 0);
    cmdbuf.bindUniformBuffer(DkStage_Vertex, 0, bd->UniformAddr, DK_UNIFORM_BUF_ALIGNMENT);

    dk::RasterizerState rasterizer;
    rasterizer.setCullMode(DkFace_None);
    dk::DepthStencilState depth;
    depth.setDepthTestEnable(false).setDepthWriteEnable(false);
    dk::ColorState color;
    color.setBlendEnable(0, true);
    dk::BlendState blend;
    blend.setFactors(DkBlendFactor_SrcAlpha, DkBlendFactor_InvSrcAlpha, DkBlendFactor_One, DkBlendFactor_InvSrcAlpha);
    cmdbuf.bindDepthStencilState(depth);
    cmdbuf.bindRasterizerState(rasterizer);
    cmdbuf.bindMultisampleState(dk::MultisampleState{});
    cmdbuf.bindBlendStates(0, blend);
    cmdbuf.bindColorState(color);
    cmdbuf.bindColorWriteState(dk::ColorWriteState{});

    cmdbuf.bindShaders(DkStageFlag_GraphicsMask, { &bd->VertShader, &bd->FragShader });

    // the app's descriptors can still be cached under the same indices
    cmdbuf.bindImageDescriptorSet(bd->ImageSetAddr, bd->Info.MaxTextures + 1);
    cmdbuf.bindSamplerDescriptorSet(bd->SamplerSetAddr, SamplerCount);
    cmdbuf.barrier(DkBarrier_None, DkInvalidateFlags_Descriptors);
}

static void ImGui_ImplDrako3d_SetupRenderState(Data* bd, Frame* frame, ImDrawData* draw_data, ImGui_ImplDrako3d_RenderState* state, float fb_width, float fb_height)
{
    dk::CmdBuf cmdbuf{state->CmdBuf};
    state->SamplerId = 0;
    BindPipeline(bd, cmdbuf);

    if (frame->Vtx)
    {
        cmdbuf.bindIdxBuffer(sizeof(ImDrawIdx) == 2 ? DkIdxFormat_Uint16 : DkIdxFormat_Uint32, frame->Idx.getGpuAddr());
        cmdbuf.bindVtxBuffer(0, frame->Vtx.getGpuAddr(), frame->Vtx.getSize());
    }

    const ImVec2 scale(2.0f / draw_data->DisplaySize.x, -2.0f / draw_data->DisplaySize.y);
    const ImVec2 offset(-1.0f - draw_data->DisplayPos.x * scale.x, 1.0f - draw_data->DisplayPos.y * scale.y);
    const ImVec2 projection[2] = { scale, offset };
    cmdbuf.pushConstants(bd->UniformAddr, DK_UNIFORM_BUF_ALIGNMENT, 0, sizeof(projection), projection);
    cmdbuf.setViewports(0, DkViewport{ 0.0f, 0.0f, fb_width, fb_height, 0.0f, 1.0f });
}

static void ImGui_ImplDrako3d_DrawCallback_ResetRenderState(const ImDrawList*, const ImDrawCmd*) {}
static ImGui_ImplDrako3d_RenderState* CurrentRenderState() { return (ImGui_ImplDrako3d_RenderState*)ImGui::GetPlatformIO().Renderer_RenderState; }
static void ImGui_ImplDrako3d_DrawCallback_SetSamplerLinear(const ImDrawList*, const ImDrawCmd*)  { CurrentRenderState()->SamplerId = 0; }
static void ImGui_ImplDrako3d_DrawCallback_SetSamplerNearest(const ImDrawList*, const ImDrawCmd*) { CurrentRenderState()->SamplerId = 1; }

void ImGui_ImplDrako3d_RenderDrawData(ImDrawData* draw_data, DkCmdBuf dk_cmdbuf)
{
    const float fb_width = draw_data->DisplaySize.x * draw_data->FramebufferScale.x;
    const float fb_height = draw_data->DisplaySize.y * draw_data->FramebufferScale.y;
    if (fb_width <= 0.0f || fb_height <= 0.0f)
        return;

    Data* bd = GetBackendData();
    dk::CmdBuf cmdbuf{dk_cmdbuf};

    // acquireImage doesn't wait for the gpu on switch 2
    bd->FrameIndex = (bd->FrameIndex + 1) % bd->Info.FramesInFlight;
    Frame* frame = &bd->Frames[bd->FrameIndex];
    frame->Fence.wait();
    ReleaseRetired(bd, frame);

    bool uploaded = false;
    if (draw_data->Textures != nullptr)
        for (ImTextureData* tex : *draw_data->Textures)
            if (tex->Status != ImTextureStatus_OK)
                uploaded |= UpdateTexture(bd, frame, cmdbuf, tex);
    for (const PendingDescriptor& pending : bd->Pending)
        cmdbuf.pushData(bd->ImageSetAddr + pending.Slot * DescriptorSize, &pending.Descriptor, DescriptorSize);
    if (uploaded || bd->Pending.Size > 0)
        cmdbuf.barrier(DkBarrier_Full, DkInvalidateFlags_Image);
    bd->Pending.resize(0);

    if (draw_data->TotalVtxCount > 0)
    {
        dk::MemBlock vtx_mem = ReserveBuffer(bd, frame->Vtx, draw_data->TotalVtxCount * sizeof(ImDrawVert));
        dk::MemBlock idx_mem = ReserveBuffer(bd, frame->Idx, draw_data->TotalIdxCount * sizeof(ImDrawIdx));
        ImDrawVert* vtx_dst = (ImDrawVert*)vtx_mem.getCpuAddr();
        ImDrawIdx* idx_dst = (ImDrawIdx*)idx_mem.getCpuAddr();
        for (const ImDrawList* draw_list : draw_data->CmdLists)
        {
            memcpy(vtx_dst, draw_list->VtxBuffer.Data, draw_list->VtxBuffer.Size * sizeof(ImDrawVert));
            memcpy(idx_dst, draw_list->IdxBuffer.Data, draw_list->IdxBuffer.Size * sizeof(ImDrawIdx));
            vtx_dst += draw_list->VtxBuffer.Size;
            idx_dst += draw_list->IdxBuffer.Size;
        }
    }

    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();
    ImGui_ImplDrako3d_RenderState render_state = {};
    render_state.CmdBuf = dk_cmdbuf;
    platform_io.Renderer_RenderState = &render_state;
    ImGui_ImplDrako3d_SetupRenderState(bd, frame, draw_data, &render_state, fb_width, fb_height);

    const ImVec2 clip_off = draw_data->DisplayPos;
    const ImVec2 clip_scale = draw_data->FramebufferScale;
    uint32_t global_vtx_offset = 0, global_idx_offset = 0;
    DkResHandle bound_texture = ~0U;
    for (const ImDrawList* draw_list : draw_data->CmdLists)
    {
        for (const ImDrawCmd& cmd : draw_list->CmdBuffer)
        {
            if (cmd.UserCallback != nullptr)
            {
                if (cmd.UserCallback == ImGui_ImplDrako3d_DrawCallback_ResetRenderState)
                    ImGui_ImplDrako3d_SetupRenderState(bd, frame, draw_data, &render_state, fb_width, fb_height);
                else
                    cmd.UserCallback(draw_list, &cmd);
                bound_texture = ~0U;
                continue;
            }

            // scissors are unsigned
            const float x0 = ImMax((cmd.ClipRect.x - clip_off.x) * clip_scale.x, 0.0f);
            const float y0 = ImMax((cmd.ClipRect.y - clip_off.y) * clip_scale.y, 0.0f);
            const float x1 = ImMin((cmd.ClipRect.z - clip_off.x) * clip_scale.x, fb_width);
            const float y1 = ImMin((cmd.ClipRect.w - clip_off.y) * clip_scale.y, fb_height);
            if (x1 <= x0 || y1 <= y0)
                continue;
            cmdbuf.setScissors(0, DkScissor{ (uint32_t)x0, (uint32_t)y0, (uint32_t)x1 - (uint32_t)x0, (uint32_t)y1 - (uint32_t)y0 });

            const DkResHandle texture = dkMakeTextureHandle((uint32_t)cmd.GetTexID(), render_state.SamplerId);
            if (texture != bound_texture)
                cmdbuf.bindTextures(DkStage_Fragment, 0, texture);
            bound_texture = texture;
            cmdbuf.drawIndexed(DkPrimitive_Triangles, cmd.ElemCount, 1, cmd.IdxOffset + global_idx_offset, cmd.VtxOffset + global_vtx_offset, 0);
        }
        global_vtx_offset += draw_list->VtxBuffer.Size;
        global_idx_offset += draw_list->IdxBuffer.Size;
    }
    platform_io.Renderer_RenderState = nullptr;

    cmdbuf.signalFence(frame->Fence);
}

ImTextureID ImGui_ImplDrako3d_AddTexture(const DkImageView* view)
{
    return (ImTextureID)AllocSlot(GetBackendData(), view);
}

void ImGui_ImplDrako3d_RemoveTexture(ImTextureID tex_id)
{
    RetireSlot(GetBackendData(), (uint32_t)tex_id);
}

bool ImGui_ImplDrako3d_Init(const ImGui_ImplDrako3d_InitInfo* info)
{
    ImGuiIO& io = ImGui::GetIO();
    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();
    IMGUI_CHECKVERSION();
    IM_ASSERT(io.BackendRendererUserData == nullptr && "Already initialized a renderer backend!");
    IM_ASSERT(info->Device != nullptr && info->Queue != nullptr && info->FramesInFlight >= 2);

    Data* bd = IM_NEW(Data)();
    bd->Info = *info;
    if (bd->Info.MaxTextures == 0)
        bd->Info.MaxTextures = 64;
    bd->Frames = new Frame[bd->Info.FramesInFlight];
    CreateShaders(bd);
    CreateDescriptorSets(bd);

    io.BackendRendererUserData = bd;
    io.BackendRendererName = "imgui_impl_drako3d";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
    platform_io.DrawCallback_ResetRenderState = ImGui_ImplDrako3d_DrawCallback_ResetRenderState;
    platform_io.DrawCallback_SetSamplerLinear = ImGui_ImplDrako3d_DrawCallback_SetSamplerLinear;
    platform_io.DrawCallback_SetSamplerNearest = ImGui_ImplDrako3d_DrawCallback_SetSamplerNearest;
    return true;
}

void ImGui_ImplDrako3d_Shutdown()
{
    Data* bd = GetBackendData();
    IM_ASSERT(bd != nullptr && "No renderer backend to shutdown, or already shutdown?");
    ImGuiIO& io = ImGui::GetIO();
    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();

    dkQueueWaitIdle(bd->Info.Queue);
    for (ImTextureData* tex : platform_io.Textures)
        if (tex->RefCount == 1 && tex->BackendUserData != nullptr)
            DestroyTexture(bd, &bd->Frames[bd->FrameIndex], tex);
    for (uint32_t i = 0; i < bd->Info.FramesInFlight; i++)
        ReleaseRetired(bd, &bd->Frames[i]);
    delete[] bd->Frames;

    io.BackendRendererName = nullptr;
    io.BackendRendererUserData = nullptr;
    io.BackendFlags &= ~(ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures);
    platform_io.ClearRendererHandlers();
    IM_DELETE(bd);
}

void ImGui_ImplDrako3d_NewFrame()
{
    IM_ASSERT(GetBackendData() != nullptr && "Context or backend not initialized! Did you call ImGui_ImplDrako3d_Init()?");
}

#endif
