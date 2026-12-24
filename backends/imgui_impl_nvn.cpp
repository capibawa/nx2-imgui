#define IMGUI_DEFINE_MATH_OPERATORS
#include "imgui_impl_nvn.h"
#include "../src/common/raster.h"
#include "imgui_impl_drako3d_shaders.h"
#include "imgui_internal.h"
#include <math.h>
#include <string.h>

static constexpr int    FrameCount = 4;           // that the gpu can be behind. a window can't have more pictures
static constexpr int    MaxTextures = 3;          // when the font needs a larger one, the last one is still in use
static constexpr int    MaxCommands = 1000;       // that fit into CommandSize
static constexpr int    FirstId = 256;            // of textures and samplers. nvn keeps those before for itself
static constexpr size_t DescriptorSize = 32;      // of a texture or sampler
static constexpr size_t TextureSize = RasterMaxTextureSize * RasterMaxTextureSize;
static constexpr size_t DrawingSize = TextureSize + 0x100000; // a new texture, and what is drawn with it
static constexpr size_t CommandSize = 0x40000, ControlSize = 0x4000;
static constexpr size_t QueueMemorySize = 0x200000;
static constexpr size_t Alignment = 0x100;        // enough for everything in Memory

static_assert(sizeof(ImDrawIdx) == 2);

// what the gpu can reach
struct alignas(0x1000) Memory
{
    // first, as nvn can't have shaders at the end of its memory
    alignas(Alignment) char VertexShader[sizeof(imgui_vsh_dksh)];
    alignas(Alignment) char FragmentShader[sizeof(imgui_fsh_dksh)];
    alignas(Alignment) char TextureIds[(FirstId + MaxTextures) * DescriptorSize];
    alignas(Alignment) char SamplerIds[(FirstId + 1) * DescriptorSize];
    alignas(0x1000) char    Textures[MaxTextures][TextureSize];
    char                    Drawings[FrameCount][DrawingSize];
    char                    Commands[FrameCount][CommandSize];
};

struct Vertex
{
    ImVec2   Pos, Uv; // in pixels of s.Size, and from 0 to 1
    uint16_t Color[4]; // half floats, in the format of the game's picture
};

struct DrawCommand
{
    ImVec4      ClipRect; // as imgui has it
    ImTextureID Texture;
    uint64_t    Vertices, Indices;
    int         VertexCount, IndexCount, FirstVertex;
};

struct Texture
{
    NvnTexture    Object;
    bool          Exists;
    uint64_t      Upload; // new pixels, or 0
    NvnCopyRegion UploadTo;
};

struct Frame
{
    NvnSync  Done;
    bool     IsBusy;
    uint32_t Number;
    alignas(16) char Control[ControlSize];
};

static struct
{
    NvnFunctions     Nvn;
    NvnDevice*       Device;
    NvnMemoryPool    Pool;
    NvnQueue         Queue;
    NvnSync          GameDone; // with what is in the picture before us
    NvnCommandBuffer Commands;
    NvnProgram       Program;
    NvnTexturePool   TextureIds;
    NvnSamplerPool   SamplerIds;
    NvnSampler       Sampler;
    bool             HasPool, HasQueue, HasSyncs, HasCommands, HasProgram, HasIds, HasSampler;
    Frame            Frames[FrameCount];
    uint32_t         LastFrame;
    bool             IsChecked, IsBroken; // the gpu can draw this, or not

    NvnPolygonState      Polygon;
    NvnColorState        Color;
    NvnChannelMaskState  ChannelMask;
    NvnDepthStencilState DepthStencil;
    NvnBlendState        Blend;
    NvnMultisampleState  Multisample;
    NvnVertexAttribState Attributes[3];
    NvnVertexStreamState Stream;

    const NvnTexture* Picture; // the game's
    NvnTextureView   PictureView;
    NvnRect          View;
    int              Format, HdrNits;
    bool             IsFlipped; // the first row is at the bottom
    ImVec2           Size;
    uint16_t         Colors[256], Alphas[256]; // for its format

    Texture          Textures[MaxTextures];
    bool             HasUploads, IsEmpty;
    ImVector<DrawCommand> DrawCommands;
    uint64_t         Projection;
    uint32_t         LastDrawing;
    uint32_t         ShownBy[FrameCount]; // the last frame of each drawing
    char*            Free;    // of the current drawing's memory
    size_t           FreeSize;
} g_State;

static Memory g_Memory;
static constexpr const char* BrokenError = "the gpu can't draw our windows";
alignas(0x1000) static char g_QueueMemory[QueueMemorySize];

static ptrdiff_t OffsetOf(const void* p) { return (const char*)p - (const char*)&g_Memory; }
static uint64_t AddressOf(const void* p) { return g_State.Nvn.MemoryPoolGetBufferAddress(&g_State.Pool) + OffsetOf(p); }

// ---- start and end

static NvnShaderControl LoadShader(char* out, const unsigned char* dksh, int stage)
{
    // nvn takes the same code as drako3d, but another description of it
    struct { uint32_t Magic, HeaderSize, CodeAt, CodeSize, ProgramAt, ProgramCount; } header;
    struct { uint32_t Type, Entry, RegisterCount, ConstantsAt, ConstantsSize, ScratchSize; } program;
    memcpy(&header, dksh, sizeof(header));
    memcpy(&program, dksh + header.ProgramAt, sizeof(program));
    memcpy(out, dksh + header.CodeAt, header.CodeSize);
    NvnShaderControl control = {};
    control.CodeEnd = control.ConstantsStart = control.TotalSize = header.CodeSize;
    control.Entry = program.Entry;
    control.RegisterCount = program.RegisterCount;
    control.Stage = stage;
    control.ColorTargets = stage == NvnStage_Fragment ? 1 : 0;
    IM_ASSERT(program.ConstantsSize == 0 && program.ScratchSize == 0);
    return control;
}

static bool MakeProgram()
{
    auto& s = g_State;
    const NvnShaderControl vertex = LoadShader(g_Memory.VertexShader, imgui_vsh_dksh, NvnStage_Vertex);
    const NvnShaderControl fragment = LoadShader(g_Memory.FragmentShader, imgui_fsh_dksh, NvnStage_Fragment);
    const NvnShader shaders[] = { { AddressOf(g_Memory.VertexShader), &vertex }, { AddressOf(g_Memory.FragmentShader), &fragment } };
    return s.Nvn.ProgramSetShaders(&s.Program, IM_COUNTOF(shaders), shaders);
}

static void SetStates()
{
    auto& s = g_State;
    const NvnFunctions& nvn = s.Nvn;
    nvn.PolygonStateSetDefaults(&s.Polygon);
    nvn.ColorStateSetDefaults(&s.Color);
    nvn.ColorStateSetBlendEnable(&s.Color, 0, true);
    nvn.ChannelMaskStateSetDefaults(&s.ChannelMask);
    nvn.DepthStencilStateSetDefaults(&s.DepthStencil);
    nvn.BlendStateSetDefaults(&s.Blend);
    nvn.BlendStateSetBlendFunc(&s.Blend, NvnBlend_SrcAlpha, NvnBlend_OneMinusSrcAlpha, NvnBlend_One, NvnBlend_OneMinusSrcAlpha);
    nvn.MultisampleStateSetDefaults(&s.Multisample);
    for (NvnVertexAttribState& attribute : s.Attributes)
        nvn.VertexAttribStateSetDefaults(&attribute);
    nvn.VertexAttribStateSetFormat(&s.Attributes[0], NvnFormat_RG32F, offsetof(Vertex, Pos));
    nvn.VertexAttribStateSetFormat(&s.Attributes[1], NvnFormat_RG32F, offsetof(Vertex, Uv));
    nvn.VertexAttribStateSetFormat(&s.Attributes[2], NvnFormat_RGBA16F, offsetof(Vertex, Color));
    nvn.VertexStreamStateSetDefaults(&s.Stream);
    nvn.VertexStreamStateSetStride(&s.Stream, sizeof(Vertex));
}

const char* ImGui_ImplNvn_Init(NvnDevice* device, NvnGetProcAddress get_function)
{
    auto& s = g_State;
    NvnFunctions& nvn = s.Nvn;
    if (s.IsBroken)
        return BrokenError;
#define LOAD(type, name, arguments) \
    if ((nvn.name = (type (*) arguments)get_function(device, "nvn" #name)) == nullptr) \
        return "the game's nvn doesn't have nvn" #name;
    NVN_FUNCTIONS(LOAD)
#undef LOAD
    s.Device = device;

    NvnMemoryPoolBuilder memory;
    nvn.MemoryPoolBuilderSetDefaults(&memory); // also forgets the device
    nvn.MemoryPoolBuilderSetDevice(&memory, device);
    nvn.MemoryPoolBuilderSetFlags(&memory, NvnMemoryPoolFlags_CpuUncached | NvnMemoryPoolFlags_GpuCached | NvnMemoryPoolFlags_ShaderCode);
    nvn.MemoryPoolBuilderSetStorage(&memory, &g_Memory, sizeof(g_Memory));
    s.HasPool = nvn.MemoryPoolInitialize(&s.Pool, &memory);
    if (!s.HasPool)
        return "nvn can't use our memory";

    NvnQueueBuilder queue;
    nvn.QueueBuilderSetDefaults(&queue);
    nvn.QueueBuilderSetDevice(&queue, device);
    nvn.QueueBuilderSetFlags(&queue, NvnQueueFlags_NoInterlock | NvnQueueFlags_NoZcull); // needs less memory
    const size_t queue_size = nvn.QueueBuilderGetQueueMemorySize(&queue);
    if (queue_size > sizeof(g_QueueMemory))
        return "our queue needs more memory than expected";
    nvn.QueueBuilderSetQueueMemory(&queue, g_QueueMemory, queue_size);
    s.HasQueue = nvn.QueueInitialize(&s.Queue, &queue);
    if (!s.HasQueue)
        return "nvn can't make a queue";

    s.HasSyncs = nvn.SyncInitialize(&s.GameDone, device);
    for (Frame& frame : s.Frames)
        s.HasSyncs &= nvn.SyncInitialize(&frame.Done, device);
    if (!s.HasSyncs)
        return "nvn can't make a sync";
    s.HasCommands = nvn.CommandBufferInitialize(&s.Commands, device);
    if (!s.HasCommands)
        return "nvn can't make a command buffer";
    s.HasProgram = nvn.ProgramInitialize(&s.Program, device);
    if (!s.HasProgram || !MakeProgram())
        return "nvn can't use our shaders";

    s.HasIds = nvn.TexturePoolInitialize(&s.TextureIds, &s.Pool, OffsetOf(g_Memory.TextureIds), FirstId + MaxTextures) &&
               nvn.SamplerPoolInitialize(&s.SamplerIds, &s.Pool, OffsetOf(g_Memory.SamplerIds), FirstId + 1);
    NvnSamplerBuilder sampler;
    nvn.SamplerBuilderSetDefaults(&sampler);
    nvn.SamplerBuilderSetDevice(&sampler, device);
    nvn.SamplerBuilderSetMinMagFilter(&sampler, NvnFilter_Linear, NvnFilter_Linear);
    nvn.SamplerBuilderSetWrapMode(&sampler, NvnWrapMode_ClampToEdge, NvnWrapMode_ClampToEdge, NvnWrapMode_ClampToEdge);
    s.HasSampler = nvn.SamplerInitialize(&s.Sampler, &sampler);
    if (!s.HasIds || !s.HasSampler)
        return "nvn can't make a sampler";
    nvn.SamplerPoolRegisterSampler(&s.SamplerIds, FirstId, &s.Sampler);
    SetStates();
    return nullptr;
}

static void WaitForFrame(uint32_t number)
{
    Frame& frame = g_State.Frames[number % FrameCount];
    // a later one waited for it already
    if (!frame.IsBusy || frame.Number != number)
        return;
    g_State.Nvn.SyncWait(&frame.Done, UINT64_MAX);
    frame.IsBusy = false;
}

static void DestroyTexture(ImTextureData* tex)
{
    auto& s = g_State;
    Texture& texture = s.Textures[tex->TexID - 1];
    for (uint32_t i = 0; i < FrameCount; i++)
        WaitForFrame(s.LastFrame - i);
    s.Nvn.TextureFinalize(&texture.Object);
    texture.Exists = false;
    texture.Upload = 0;
    tex->SetTexID(ImTextureID_Invalid);
    tex->SetStatus(ImTextureStatus_Destroyed);
}

void ImGui_ImplNvn_Shutdown()
{
    auto& s = g_State;
    // nvn would wait for it forever
    if (s.IsBroken)
        return;
    // imgui makes them again
    if (ImGui::GetCurrentContext() != nullptr)
        for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
            if (tex->TexID != ImTextureID_Invalid)
                DestroyTexture(tex);
    if (s.HasSampler)
        s.Nvn.SamplerFinalize(&s.Sampler);
    if (s.HasIds)
    {
        s.Nvn.SamplerPoolFinalize(&s.SamplerIds);
        s.Nvn.TexturePoolFinalize(&s.TextureIds);
    }
    if (s.HasProgram)
        s.Nvn.ProgramFinalize(&s.Program);
    if (s.HasCommands)
        s.Nvn.CommandBufferFinalize(&s.Commands);
    if (s.HasQueue)
        s.Nvn.QueueFinalize(&s.Queue); // waits for the gpu
    if (s.HasSyncs)
    {
        s.Nvn.SyncFinalize(&s.GameDone);
        for (Frame& frame : s.Frames)
            s.Nvn.SyncFinalize(&frame.Done);
    }
    if (s.HasPool)
        s.Nvn.MemoryPoolFinalize(&s.Pool);
    s.HasSampler = s.HasIds = s.HasProgram = s.HasCommands = s.HasQueue = s.HasSyncs = s.HasPool = false;
    for (Frame& frame : s.Frames)
        frame.IsBusy = false;
    s.IsChecked = false;
    s.IsEmpty = true;
}

// ---- the game's picture

// of a color from 0 to 1, as hdr10 stores it
static float EncodePq(float linear, int nits)
{
    const float y = powf(linear * nits / 10000, 0.1593017578125f);
    return powf((0.8359375f + 18.8515625f * y) / (1 + 18.6875f * y), 78.84375f);
}

static uint16_t ToHalfFloat(float v)
{
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    // almost black
    return v < 1.0f / (1 << 14) ? 0 : ((bits + 0x1000) >> 13) - ((127 - 15) << 10);
}

// the gpu would convert the colors for srgb formats, and blend them in another way than imgui expects
static int WithoutSrgb(int format)
{
    switch (format)
    {
        case NvnFormat_RGBA8_SRGB: return NvnFormat_RGBA8;
        case NvnFormat_RGBX8_SRGB: return NvnFormat_RGBX8;
        case NvnFormat_BGRA8_SRGB: return NvnFormat_BGRA8;
        case NvnFormat_BGRX8_SRGB: return NvnFormat_BGRX8;
        default:                   return format;
    }
}

// false if the format isn't known
static bool SetEncoding(int format, int hdr_nits)
{
    auto& s = g_State;
    bool is_linear = false, is_pq = false;
    switch (WithoutSrgb(format))
    {
        case NvnFormat_RGBA8:
        case NvnFormat_RGBX8:
        case NvnFormat_BGRA8:
        case NvnFormat_BGRX8:
            break;
        case NvnFormat_RGB10A2:
            is_pq = hdr_nits != 0;
            break;
        case NvnFormat_RGBA16F:
        case NvnFormat_RGBX16F:
            is_linear = true;
            break;
        default:
            return false;
    }
    for (int i = 0; i < 256; i++)
    {
        const float color = i / 255.0f, linear = powf(color, 2.2f);
        s.Colors[i] = ToHalfFloat(is_pq ? EncodePq(linear, hdr_nits) : !is_linear ? color : hdr_nits != 0 ? linear * hdr_nits / 80 : linear);
        s.Alphas[i] = ToHalfFloat(color);
    }
    return true;
}

const char* ImGui_ImplNvn_SetTarget(const NvnWindow* window, const NvnTexture* picture, int hdr_nits)
{
    auto& s = g_State;
    s.Picture = picture;
    s.Nvn.WindowGetCrop(window, &s.View);
    if (s.View.Width == 0)
        s.View = { 0, 0, s.Nvn.TextureGetWidth(picture), s.Nvn.TextureGetHeight(picture) };
    s.IsFlipped = s.Nvn.DeviceGetWindowOriginMode(s.Device) == NvnWindowOrigin_LowerLeft;

    const int format = s.Nvn.TextureGetFormat(picture);
    if (format != s.Format || hdr_nits != s.HdrNits)
    {
        if (!SetEncoding(format, hdr_nits))
            return "the game's picture has a format that isn't supported";
        s.Format = format;
        s.HdrNits = hdr_nits;
        s.IsEmpty = true;
        s.Nvn.TextureViewSetDefaults(&s.PictureView);
        s.Nvn.TextureViewSetFormat(&s.PictureView, WithoutSrgb(format));
    }
    // no others, as games can change theirs all the time, and imgui makes new letters for each. those for more need too much memory
    const float height = s.View.Height <= 720 ? 720 : s.View.Height <= 1080 ? 1080 : 1440;
    if (s.Size.y != height)
    {
        s.Size = ImVec2(height * 16 / 9, height);
        s.IsEmpty = true;
    }
    return nullptr;
}

ImVec2 ImGui_ImplNvn_GetSize() { return g_State.Size; }

bool ImGui_ImplNvn_IsEmpty() { return g_State.IsEmpty; }

// ---- what imgui drew

// of the current drawing's memory. null if there isn't enough left
static char* Allocate(size_t size)
{
    auto& s = g_State;
    size = (size + Alignment - 1) & ~(Alignment - 1);
    if (size > s.FreeSize)
        return nullptr;
    s.FreeSize -= size;
    s.Free += size;
    return s.Free - size;
}

static const char* MakeTexture(ImTextureData* tex)
{
    auto& s = g_State;
    const NvnFunctions& nvn = s.Nvn;
    IM_ASSERT(tex->Format == ImTextureFormat_Alpha8);
    int index = 0;
    while (index < MaxTextures && s.Textures[index].Exists)
        index++;
    if (index == MaxTextures)
        return "the font has too many textures at once";
    NvnTextureBuilder builder;
    nvn.TextureBuilderSetDefaults(&builder);
    nvn.TextureBuilderSetDevice(&builder, s.Device);
    nvn.TextureBuilderSetTarget(&builder, NvnTextureTarget_2D);
    nvn.TextureBuilderSetFormat(&builder, NvnFormat_R8);
    nvn.TextureBuilderSetSize2D(&builder, tex->Width, tex->Height);
    nvn.TextureBuilderSetSwizzle(&builder, NvnSwizzle_One, NvnSwizzle_One, NvnSwizzle_One, NvnSwizzle_Red);
    if (nvn.TextureBuilderGetStorageSize(&builder) > TextureSize)
        return "the font's texture needs more memory than expected";
    nvn.TextureBuilderSetStorage(&builder, &s.Pool, OffsetOf(g_Memory.Textures[index]));
    Texture& texture = s.Textures[index];
    texture.Exists = nvn.TextureInitialize(&texture.Object, &builder);
    if (!texture.Exists)
        return "nvn can't make the font's texture";
    nvn.TexturePoolRegisterTexture(&s.TextureIds, FirstId + index, &texture.Object, nullptr);
    tex->SetTexID(index + 1);
    return nullptr;
}

static const char* UpdateTexture(ImTextureData* tex)
{
    auto& s = g_State;
    const bool is_new = tex->Status == ImTextureStatus_WantCreate;
    const ImTextureRect rect = is_new ? ImTextureRect{ 0, 0, (unsigned short)tex->Width, (unsigned short)tex->Height } : tex->UpdateRect;
    char* pixels = Allocate((size_t)rect.w * rect.h);
    if (pixels == nullptr)
        return "the font changed too much at once";
    if (const char* error = is_new ? MakeTexture(tex) : nullptr)
        return error;
    for (int y = 0; y < rect.h; y++)
        memcpy(pixels + (size_t)y * rect.w, tex->GetPixelsAt(rect.x, rect.y + y), rect.w);
    Texture& texture = s.Textures[tex->TexID - 1];
    texture.Upload = AddressOf(pixels);
    texture.UploadTo = { rect.x, rect.y, 0, rect.w, rect.h, 1 };
    s.HasUploads = true;
    tex->SetStatus(ImTextureStatus_OK);
    return nullptr;
}

static const char* UpdateTextures(const ImVector<ImTextureData*>& textures)
{
    // first, as there is only space for a few
    for (ImTextureData* tex : textures)
        if (tex->Status == ImTextureStatus_WantDestroy && tex->UnusedFrames > 0 && tex->TexID != ImTextureID_Invalid)
            DestroyTexture(tex);
    for (ImTextureData* tex : textures)
        if (tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates)
            if (const char* error = UpdateTexture(tex))
                return error;
    return nullptr;
}

static void AlignLetters(Vertex* out, const ImDrawList* list, const ImDrawCmd& cmd, ImVec2 tex_size)
{
    const ImDrawVert* vtx = list->VtxBuffer.Data + cmd.VtxOffset;
    const ImDrawIdx* idx = list->IdxBuffer.Data + cmd.IdxOffset;
    const ImDrawIdx* end = idx + cmd.ElemCount;
    while (idx < end)
    {
        const bool is_rect = Raster_IsRect(vtx, idx, (int)(end - idx));
        if (is_rect)
        {
            const Vertex& a = out[idx[0]], &c = out[idx[2]];
            const ImVec2 move = Raster_GetMoveToPixels(a.Pos, c.Pos, a.Uv * tex_size, c.Uv * tex_size);
            for (const int i : { 0, 1, 2, 5 })
                out[idx[i]].Pos += move;
        }
        idx += is_rect ? 6 : 3;
    }
}

const char* ImGui_ImplNvn_RenderDrawData(const ImDrawData* draw_data)
{
    auto& s = g_State;
    s.IsEmpty = false;
    s.DrawCommands.resize(0);
    const uint32_t index = ++s.LastDrawing % FrameCount;
    // the game can't be that far ahead, so this doesn't take long
    WaitForFrame(s.ShownBy[index]);
    s.Free = g_Memory.Drawings[index];
    s.FreeSize = DrawingSize;
    // to -1 to 1, with 1 at the top
    ImVec2* projection = (ImVec2*)Allocate(2 * sizeof(ImVec2));
    projection[0] = ImVec2(2 / s.Size.x, -2 / s.Size.y);
    projection[1] = ImVec2(-1, 1);
    s.Projection = AddressOf(projection);
    if (const char* error = UpdateTextures(*draw_data->Textures))
        return error;

    static ImVector<Vertex> vertices; // the gpu's memory is slow to read
    const float scale = s.Size.y / 720;
    for (const ImDrawList* list : draw_data->CmdLists)
    {
        vertices.resize(list->VtxBuffer.Size);
        for (int i = 0; i < vertices.Size; i++)
        {
            const ImDrawVert& in = list->VtxBuffer[i];
            const auto get = [&](int shift) { return in.col >> shift & 0xFF; };
            vertices[i] = { in.pos * scale, in.uv, { s.Colors[get(IM_COL32_R_SHIFT)], s.Colors[get(IM_COL32_G_SHIFT)],
                                                     s.Colors[get(IM_COL32_B_SHIFT)], s.Alphas[get(IM_COL32_A_SHIFT)] } };
        }
        char* gpu_vertices = Allocate(vertices.size_in_bytes());
        char* gpu_indices = Allocate(list->IdxBuffer.size_in_bytes());
        if (gpu_vertices == nullptr || gpu_indices == nullptr || s.DrawCommands.Size + list->CmdBuffer.Size > MaxCommands)
            return "there is too much to draw";
        for (const ImDrawCmd& cmd : list->CmdBuffer)
        {
            const ImTextureData* tex = cmd.TexRef._TexData;
            // textures that aren't imgui's can't be drawn
            if (tex == nullptr || cmd.UserCallback != nullptr || cmd.ElemCount == 0)
                continue;
            AlignLetters(vertices.Data + cmd.VtxOffset, list, cmd, ImVec2((float)tex->Width, (float)tex->Height));
            s.DrawCommands.push_back({ cmd.ClipRect, tex->TexID, AddressOf(gpu_vertices), AddressOf(gpu_indices) + cmd.IdxOffset * sizeof(ImDrawIdx),
                                       vertices.Size, (int)cmd.ElemCount, (int)cmd.VtxOffset });
        }
        memcpy(gpu_vertices, vertices.Data, vertices.size_in_bytes());
        memcpy(gpu_indices, list->IdxBuffer.Data, list->IdxBuffer.size_in_bytes());
    }
    return nullptr;
}

// ---- on top of the game's picture

static void RecordUploads()
{
    auto& s = g_State;
    for (Texture& texture : s.Textures)
    {
        if (texture.Upload != 0)
            s.Nvn.CommandBufferCopyBufferToTexture(&s.Commands, texture.Upload, &texture.Object, nullptr, &texture.UploadTo, 0);
        texture.Upload = 0;
    }
    s.HasUploads = false;
    // the cpu changed what the others are for
    s.Nvn.CommandBufferBarrier(&s.Commands, NvnBarrier_OrderPrimitives | NvnBarrier_OrderFragments | NvnBarrier_InvalidateTexture |
                                            NvnBarrier_InvalidateShader | NvnBarrier_InvalidateIds);
}

static void RecordStates()
{
    auto& s = g_State;
    const NvnFunctions& nvn = s.Nvn;
    const NvnTextureView* view = &s.PictureView;
    nvn.CommandBufferSetTexturePool(&s.Commands, &s.TextureIds);
    nvn.CommandBufferSetSamplerPool(&s.Commands, &s.SamplerIds);
    nvn.CommandBufferSetRenderTargets(&s.Commands, 1, &s.Picture, &view, nullptr, nullptr);
    nvn.CommandBufferSetViewport(&s.Commands, s.View.X, s.View.Y, s.View.Width, s.View.Height);
    nvn.CommandBufferBindProgram(&s.Commands, &s.Program, NvnStageBits_Graphics);
    nvn.CommandBufferBindPolygonState(&s.Commands, &s.Polygon);
    nvn.CommandBufferBindColorState(&s.Commands, &s.Color);
    nvn.CommandBufferBindChannelMaskState(&s.Commands, &s.ChannelMask);
    nvn.CommandBufferBindDepthStencilState(&s.Commands, &s.DepthStencil);
    nvn.CommandBufferBindBlendState(&s.Commands, &s.Blend);
    nvn.CommandBufferBindMultisampleState(&s.Commands, &s.Multisample);
    nvn.CommandBufferBindVertexAttribState(&s.Commands, IM_COUNTOF(s.Attributes), s.Attributes);
    nvn.CommandBufferBindVertexStreamState(&s.Commands, 1, &s.Stream);
    nvn.CommandBufferBindUniformBuffer(&s.Commands, NvnStage_Vertex, 0, s.Projection, Alignment);
}

static void RecordDraws()
{
    auto& s = g_State;
    const NvnFunctions& nvn = s.Nvn;
    const auto get_x = [&](float x) { return ImClamp(Raster_GetFirstPixel(x * s.View.Width / 1280), 0, s.View.Width); };
    const auto get_y = [&](float y) { return ImClamp(Raster_GetFirstPixel(y * s.View.Height / 720), 0, s.View.Height); };
    ImTextureID texture = ImTextureID_Invalid;
    uint64_t vertices = 0;
    for (const DrawCommand& cmd : s.DrawCommands)
    {
        const int x0 = get_x(cmd.ClipRect.x), x1 = get_x(cmd.ClipRect.z), y0 = get_y(cmd.ClipRect.y), y1 = get_y(cmd.ClipRect.w);
        if (x0 >= x1 || y0 >= y1)
            continue;
        nvn.CommandBufferSetScissor(&s.Commands, s.View.X + x0, s.View.Y + (s.IsFlipped ? s.View.Height - y1 : y0), x1 - x0, y1 - y0);
        if (cmd.Texture != texture)
            nvn.CommandBufferBindTexture(&s.Commands, NvnStage_Fragment, 0, nvn.DeviceGetTextureHandle(s.Device, FirstId + (int)cmd.Texture - 1, FirstId));
        if (cmd.Vertices != vertices)
            nvn.CommandBufferBindVertexBuffer(&s.Commands, 0, cmd.Vertices, cmd.VertexCount * sizeof(Vertex));
        texture = cmd.Texture;
        vertices = cmd.Vertices;
        nvn.CommandBufferDrawElementsBaseVertex(&s.Commands, NvnPrimitive_Triangles, NvnIndexType_16Bit, cmd.IndexCount, cmd.Indices, cmd.FirstVertex);
    }
}

const char* ImGui_ImplNvn_Show(NvnQueue* game_queue)
{
    auto& s = g_State;
    const NvnFunctions& nvn = s.Nvn;
    if (s.DrawCommands.Size == 0 && !s.HasUploads)
        return nullptr;
    const uint32_t number = ++s.LastFrame;
    WaitForFrame(number - FrameCount);
    Frame& frame = s.Frames[number % FrameCount];
    nvn.CommandBufferAddCommandMemory(&s.Commands, &s.Pool, OffsetOf(g_Memory.Commands[number % FrameCount]), CommandSize);
    nvn.CommandBufferAddControlMemory(&s.Commands, frame.Control, sizeof(frame.Control));
    nvn.CommandBufferBeginRecording(&s.Commands);
    RecordUploads();
    if (s.DrawCommands.Size > 0)
    {
        RecordStates();
        RecordDraws();
    }
    const uint64_t commands = nvn.CommandBufferEndRecording(&s.Commands);

    // after what the game drew, and before it shows that
    nvn.QueueFenceSync(game_queue, &s.GameDone, NvnSyncCondition_AllCommands, 0);
    nvn.QueueFlush(game_queue);
    nvn.QueueWaitSync(&s.Queue, &s.GameDone);
    nvn.QueueSubmitCommands(&s.Queue, 1, &commands);
    nvn.QueueFenceSync(&s.Queue, &frame.Done, NvnSyncCondition_AllCommands, 0);
    nvn.QueueFlush(&s.Queue);
    // if the gpu can't draw this, the game would wait for it forever
    if (!s.IsChecked)
    {
        NvnQueueError error;
        s.IsBroken = nvn.SyncWait(&frame.Done, 1000000000) >= NvnSyncWaitResult_TimedOut || nvn.QueueGetError(&s.Queue, &error) != 0;
        if (s.IsBroken)
            return BrokenError;
        s.IsChecked = true;
    }
    nvn.QueueWaitSync(game_queue, &frame.Done);
    frame.Number = number;
    frame.IsBusy = true;
    s.ShownBy[s.LastDrawing % FrameCount] = number;
    return nullptr;
}
