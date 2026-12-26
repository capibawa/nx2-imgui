#define IMGUI_DEFINE_MATH_OPERATORS
#include "imgui_impl_nvn.h"
#include "../src/common/raster.h"
#include "imgui_impl_drako3d_shaders.h"
#include "imgui_impl_nvn_shaders.h"
#include "imgui_internal.h"
#include <algorithm>
#include <math.h>
#include <string.h>

static constexpr int    FrameCount = 4;           // that the gpu can be behind. a window can't have more pictures
static constexpr int    MaxTextures = 3;          // when the font needs a larger one, the last one is still in use
static constexpr int    MaxCommands = 1000;
static constexpr int    FirstId = 256;            // of textures and samplers. nvn keeps those before for itself
static constexpr int    FirstImageId = FirstId + MaxTextures; // each command of the drawings has one, for a texture of the game
static constexpr size_t DescriptorSize = 32;      // of a texture or sampler
static constexpr size_t TextureSize = RasterMaxTextureSize * RasterMaxTextureSize; // of the largest
static constexpr size_t MinDrawingsSize = TextureSize + 0x100000; // a new texture, and what is drawn with it
static constexpr size_t FirstCommandSize = 0x8000, CommandSize = 0x200, ControlSize = 0x4000;
static constexpr size_t PageSize = 0x1000;
static constexpr size_t Alignment = 0x100;        // enough for everything in Memory but textures

static_assert(sizeof(ImDrawIdx) == 2);

// what the gpu can reach
struct alignas(PageSize) Memory
{
    // first, as nvn can't have shaders at the end of its memory
    alignas(Alignment) char VertexShader[sizeof(imgui_vsh_dksh)];
    alignas(Alignment) char FragmentShader[sizeof(imgui_fsh_dksh)];
    alignas(Alignment) char ImageShader[sizeof(image_fsh_dksh)];
    alignas(Alignment) char TextureIds[(FirstImageId + FrameCount * MaxCommands) * DescriptorSize];
    alignas(Alignment) char SamplerIds[(FirstId + 1) * DescriptorSize];
    alignas(PageSize) char  Textures[2 * TextureSize]; // the last one is still in use when the font needs another
    char                    Commands[0x90000];
    char                    Drawings[0x380000]; // the end is for our queue, only nvn knows how much that needs
};
static_assert(FirstCommandSize + MaxCommands * CommandSize <= sizeof(Memory::Commands));

struct Space
{
    char*  Start;
    size_t Size;
    bool   Overlaps(const Space& other) const { return Start < other.Start + other.Size && other.Start < Start + Size; }
};

// what the gpu needs until it's done with a frame. each part comes after the last one
struct Ring
{
    struct Part { Space At; uint32_t LastFrame; };
    Space Memory;
    Part  Parts[FrameCount];
};

struct Vertex
{
    ImVec2   Pos, Uv; // in pixels of s.Size, and from 0 to 1
    uint16_t Color[4]; // half floats, in the format of the game's picture
};

struct Projection { ImVec2 Scale, Move; };

struct DrawCommand
{
    ImVec4      ClipRect; // as imgui has it
    int         TextureId;
    uint64_t    ImageUniforms; // for a texture of the game, or 0
    uint64_t    Vertices, Indices;
    int         VertexCount, IndexCount, FirstVertex;
};

// what the image shader takes
struct Encoding
{
    float Curve; // 1 from srgb's to linear light, -1 for the other way, or 0
    float Scale, IsPq;
};

struct Texture
{
    NvnTexture    Object;
    Space         Memory;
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
    NvnProgram       Program, ImageProgram;
    NvnTexturePool   TextureIds;
    NvnSamplerPool   SamplerIds;
    NvnSampler       Sampler;
    bool             HasPool, HasQueue, HasSyncs, HasCommands, HasProgram, HasImageProgram, HasIds, HasSampler;
    Frame            Frames[FrameCount];
    uint32_t         LastFrame;
    bool             IsChecked, AreImagesChecked, IsBroken; // the gpu can draw this, or not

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
    Encoding         ImageEncoding; // for its format

    Texture          Textures[MaxTextures];
    bool             HasUploads, IsEmpty, HasImages;
    ImVector<DrawCommand> DrawCommands;
    uint64_t         Projection, ImageUniforms, LinearImageUniforms;
    Ring             Recordings, Drawings;
    uint32_t         LastDrawing;
    Space            Free; // of the current drawing's memory
} g_State;

static Memory g_Memory;
static constexpr const char* BrokenError = "the gpu can't draw our windows";

static size_t Align(size_t size, size_t alignment) { return (size + alignment - 1) & ~(alignment - 1); }
static ptrdiff_t OffsetOf(const void* p) { return (const char*)p - (const char*)&g_Memory; }
static uint64_t AddressOf(const void* p) { return g_State.Nvn.MemoryPoolGetBufferAddress(&g_State.Pool) + OffsetOf(p); }

// ---- start and end

static const char* MakePrograms()
{
    auto& s = g_State;
    NvnShaderControl vertex, fragment, image;
    if (const char* error = LoadNvnShader(&vertex, g_Memory.VertexShader, imgui_vsh_dksh))
        return error;
    if (const char* error = LoadNvnShader(&fragment, g_Memory.FragmentShader, imgui_fsh_dksh))
        return error;
    if (const char* error = LoadNvnShader(&image, g_Memory.ImageShader, image_fsh_dksh))
        return error;
    const NvnShader shaders[] = { { AddressOf(g_Memory.VertexShader), &vertex }, { AddressOf(g_Memory.FragmentShader), &fragment } };
    const NvnShader image_shaders[] = { shaders[0], { AddressOf(g_Memory.ImageShader), &image } };
    return s.Nvn.ProgramSetShaders(&s.Program, IM_COUNTOF(shaders), shaders) &&
           s.Nvn.ProgramSetShaders(&s.ImageProgram, IM_COUNTOF(image_shaders), image_shaders) ? nullptr : "nvn can't use our shaders";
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

    NvnQueueBuilder queue;
    nvn.QueueBuilderSetDefaults(&queue);
    nvn.QueueBuilderSetDevice(&queue, device);
    nvn.QueueBuilderSetFlags(&queue, NvnQueueFlags_NoInterlock | NvnQueueFlags_NoZcull); // needs less memory
    const size_t queue_size = nvn.QueueBuilderGetQueueMemorySize(&queue), queue_pages = Align(queue_size, PageSize);
    if (queue_pages > sizeof(g_Memory.Drawings) - MinDrawingsSize)
        return "our queue needs more memory than expected";
    const size_t pool_size = sizeof(g_Memory) - queue_pages;
    s.Recordings = { { g_Memory.Commands, sizeof(g_Memory.Commands) } };
    s.Drawings = { { g_Memory.Drawings, sizeof(g_Memory.Drawings) - queue_pages } };

    NvnMemoryPoolBuilder memory;
    nvn.MemoryPoolBuilderSetDefaults(&memory); // also forgets the device
    nvn.MemoryPoolBuilderSetDevice(&memory, device);
    nvn.MemoryPoolBuilderSetFlags(&memory, NvnMemoryPoolFlags_CpuUncached | NvnMemoryPoolFlags_GpuCached | NvnMemoryPoolFlags_ShaderCode);
    nvn.MemoryPoolBuilderSetStorage(&memory, &g_Memory, pool_size);
    s.HasPool = nvn.MemoryPoolInitialize(&s.Pool, &memory);
    if (!s.HasPool)
        return "nvn can't use our memory";

    nvn.QueueBuilderSetQueueMemory(&queue, (char*)&g_Memory + pool_size, queue_size);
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
    s.HasImageProgram = nvn.ProgramInitialize(&s.ImageProgram, device);
    if (!s.HasProgram || !s.HasImageProgram)
        return "nvn can't make a program";
    if (const char* error = MakePrograms())
        return error;

    s.HasIds = nvn.TexturePoolInitialize(&s.TextureIds, &s.Pool, OffsetOf(g_Memory.TextureIds), FirstImageId + FrameCount * MaxCommands) &&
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

// waits until the gpu is done with what was there before
static Space Reserve(Ring& ring, uint32_t index, size_t size)
{
    const Space& last = ring.Parts[(index - 1) % FrameCount].At;
    Space space = { last.Size == 0 ? ring.Memory.Start : last.Start + last.Size, size };
    if (space.Start + size > ring.Memory.Start + ring.Memory.Size)
        space.Start = ring.Memory.Start;
    Ring::Part& part = ring.Parts[index % FrameCount];
    for (const Ring::Part& other : ring.Parts)
        if (&other == &part || space.Overlaps(other.At))
            WaitForFrame(other.LastFrame);
    part = { space, 0 };
    return space;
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
    if (s.HasImageProgram)
        s.Nvn.ProgramFinalize(&s.ImageProgram);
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
    s.HasSampler = s.HasIds = s.HasProgram = s.HasImageProgram = s.HasCommands = s.HasQueue = s.HasSyncs = s.HasPool = false;
    for (Frame& frame : s.Frames)
        frame.IsBusy = false;
    s.IsChecked = s.AreImagesChecked = false;
    s.IsEmpty = true;
}

// ---- the game's picture

static float ToPq(float v)
{
    const float y = powf(v, 0.1593017578125f);
    return powf((0.8359375f + 18.8515625f * y) / (1 + 18.6875f * y), 78.84375f);
}

static uint16_t ToHalfFloat(float v)
{
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    // almost black
    return v < 1.0f / (1 << 14) ? 0 : ((bits + 0x1000) >> 13) - ((127 - 15) << 10);
}

struct Rgb { float Values[3]; };

// a color as the game's picture stores it. image_fsh.glsl does the same
static Rgb Encode(const ImVec4& color)
{
    const Encoding& encoding = g_State.ImageEncoding;
    if (encoding.Curve == 0)
        return { color.x, color.y, color.z };
    // the console's own for the overlay. with a gamma of 2.2, dark colors would be darker
    const auto to_linear = [&](float v) { return (v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f)) * encoding.Scale; };
    const float r = to_linear(color.x), g = to_linear(color.y), b = to_linear(color.z);
    if (encoding.IsPq == 0)
        return { r, g, b };
    // hdr10 has stronger primaries than srgb. from itu-r bt.2087
    return { ToPq(0.6274f * r + 0.3293f * g + 0.0433f * b), ToPq(0.0691f * r + 0.9195f * g + 0.0114f * b), ToPq(0.0164f * r + 0.0880f * g + 0.8956f * b) };
}

struct EncodedColor
{
    ImU32    Color;
    uint16_t Encoded[4];
};

// the gpu blends what the picture stores. for hdr and linear pictures, a see-through color would look duller or brighter than
// in imgui's colors. most of them are on top of a window, so this gives them the alpha that is right there
static void EncodeForBlending(EncodedColor& out, const ImVec4& window)
{
    const ImVec4 color = ImGui::ColorConvertU32ToFloat4(out.Color);
    Rgb rgb = Encode(color);
    float alpha = color.w;
    if (g_State.ImageEncoding.Curve != 0 && alpha > 0 && alpha < 1)
    {
        const Rgb below = Encode(window), mixed = Encode(ImLerp(window, color, alpha));
        float new_alpha = 0;
        for (int i = 0; i < 3; i++)
        {
            const float range = rgb.Values[i] - below.Values[i];
            // the largest one, or a color could get stronger than it is
            new_alpha = ImMax(new_alpha, fabsf(range) > 0.0001f ? ImSaturate((mixed.Values[i] - below.Values[i]) / range) : 0);
        }
        // the same color as the window has none
        alpha = new_alpha > 0 ? new_alpha : alpha;
        for (int i = 0; i < 3; i++)
            rgb.Values[i] = below.Values[i] + (mixed.Values[i] - below.Values[i]) / alpha;
    }
    for (int i = 0; i < 3; i++)
        out.Encoded[i] = ToHalfFloat(rgb.Values[i]);
    out.Encoded[3] = ToHalfFloat(alpha);
}

// the gpu would convert the colors for srgb formats, and blend them in another way than imgui expects
static int WithoutSrgb(int format)
{
    switch (format)
    {
        case NvnFormat_BC7_SRGB:   return NvnFormat_BC7;
        case NvnFormat_RGBA8_SRGB: return NvnFormat_RGBA8;
        case NvnFormat_RGBX8_SRGB: return NvnFormat_RGBX8;
        case NvnFormat_BGRA8_SRGB: return NvnFormat_BGRA8;
        case NvnFormat_BGRX8_SRGB: return NvnFormat_BGRX8;
    }
    if (format >= NvnFormat_DXT1_SRGB && format < NvnFormat_DXT1_SRGB + 4)
        return format - NvnFormat_DXT1_SRGB + NvnFormat_DXT1;
    if (format >= NvnFormat_ASTC_SRGB && format < NvnFormat_ASTC_SRGB + 14)
        return format - NvnFormat_ASTC_SRGB + NvnFormat_ASTC;
    return format;
}

// games draw their scene in these. the others have colors like imgui's, or none
static bool IsLinear(int format)
{
    switch (format)
    {
        case NvnFormat_RGBA16F:
        case NvnFormat_RGBX16F:
        case NvnFormat_RGBA32F:
        case NvnFormat_R11G11B10F:
        case NvnFormat_RGB9E5F:
        case NvnFormat_BC6H:
        case NvnFormat_BC6H_U:
            return true;
        default:
            return false;
    }
}

// false if the format isn't known
static bool SetEncoding(int format, int hdr_nits)
{
    auto& s = g_State;
    s.ImageEncoding = { 0, 1, 0 };
    switch (WithoutSrgb(format))
    {
        case NvnFormat_RGBA8:
        case NvnFormat_RGBX8:
        case NvnFormat_BGRA8:
        case NvnFormat_BGRX8:
            break;
        case NvnFormat_RGB10A2:
            if (hdr_nits != 0)
                s.ImageEncoding = { 1, hdr_nits / 10000.0f, 1 };
            break;
        case NvnFormat_RGBA16F:
        case NvnFormat_RGBX16F:
            s.ImageEncoding = { 1, hdr_nits != 0 ? hdr_nits / 80.0f : 1, 0 };
            break;
        default:
            return false;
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
        {
            s.Format = 0; // or the last one would come back without its encoding
            return "the game's picture has a format that isn't supported";
        }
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

bool ImGui_ImplNvn_IsOutdated() { return g_State.IsEmpty || g_State.HasImages; }

// ---- what imgui drew

static ImTextureRect GetChanges(const ImTextureData* tex)
{
    if (tex->Status == ImTextureStatus_WantCreate)
        return { 0, 0, (unsigned short)tex->Width, (unsigned short)tex->Height };
    return tex->Status == ImTextureStatus_WantUpdates ? tex->UpdateRect : ImTextureRect{};
}

// what a drawing allocates
static size_t GetDrawingSize(const ImDrawData* draw_data)
{
    size_t size = Align(sizeof(Projection), Alignment) + 2 * Align(sizeof(Encoding), Alignment);
    for (const ImTextureData* tex : *draw_data->Textures)
        size += Align((size_t)GetChanges(tex).w * GetChanges(tex).h, Alignment);
    for (const ImDrawList* list : draw_data->CmdLists)
        size += Align(list->VtxBuffer.Size * sizeof(Vertex), Alignment) + Align(list->IdxBuffer.size_in_bytes(), Alignment);
    return size;
}

// of the current drawing's memory. null if there isn't enough left
static char* Allocate(size_t size)
{
    Space& free = g_State.Free;
    size = Align(size, Alignment);
    if (size > free.Size)
        return nullptr;
    free = { free.Start + size, free.Size - size };
    return free.Start - size;
}

// null if there isn't enough left
static char* FindTextureMemory(size_t size)
{
    const auto& textures = g_State.Textures;
    Space space = { g_Memory.Textures, size };
    const auto is_there = [&](const Texture& texture) { return texture.Exists && space.Overlaps(texture.Memory); };
    for (const Texture* other; (other = std::find_if(textures, textures + MaxTextures, is_there)) != textures + MaxTextures;)
        space.Start = other->Memory.Start + other->Memory.Size;
    return space.Start + size <= g_Memory.Textures + sizeof(g_Memory.Textures) ? space.Start : nullptr;
}

static uint64_t AddUniforms(const Encoding& encoding)
{
    char* out = Allocate(sizeof(encoding));
    memcpy(out, &encoding, sizeof(encoding));
    return AddressOf(out);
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
    const size_t size = Align(nvn.TextureBuilderGetStorageSize(&builder), PageSize);
    char* memory = FindTextureMemory(size);
    if (memory == nullptr)
        return "the font's textures need more memory than expected";
    nvn.TextureBuilderSetStorage(&builder, &s.Pool, OffsetOf(memory));
    Texture& texture = s.Textures[index];
    texture.Memory = { memory, size };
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
    const ImTextureRect rect = GetChanges(tex);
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

// the image shader converts them after the texture's, in the same way
static void UseImageColors(Vertex* out, const ImDrawList* list, const ImDrawCmd& cmd)
{
    const ImDrawIdx* idx = list->IdxBuffer.Data + cmd.IdxOffset;
    for (unsigned int i = 0; i < cmd.ElemCount; i++)
    {
        const ImU32 color = list->VtxBuffer[cmd.VtxOffset + idx[i]].col;
        const int shifts[] = { IM_COL32_R_SHIFT, IM_COL32_G_SHIFT, IM_COL32_B_SHIFT, IM_COL32_A_SHIFT };
        for (int channel = 0; channel < 4; channel++)
            out[idx[i]].Color[channel] = ToHalfFloat((color >> shifts[channel] & 0xFF) / 255.0f);
    }
}

// the gpu reads what is written here later, so each command has an id of its own
static const char* RegisterImage(int id, ImTextureID image, uint64_t* uniforms)
{
    auto& s = g_State;
    const NvnFunctions& nvn = s.Nvn;
    const NvnTexture* texture = (const NvnTexture*)(image & ~(ImTextureID)1);
    NvnTextureView view;
    nvn.TextureViewSetDefaults(&view);
    switch (nvn.TextureGetTarget(texture))
    {
        case NvnTextureTarget_2D:
            break;
        // their first picture
        case NvnTextureTarget_2DArray:
        case NvnTextureTarget_Cubemap:
        case NvnTextureTarget_CubemapArray:
            nvn.TextureViewSetTarget(&view, NvnTextureTarget_2D);
            nvn.TextureViewSetLayers(&view, 0, 1);
            break;
        default:
            return "only 2d textures, cubemaps and arrays of them can be shown";
    }
    const int format = nvn.TextureGetFormat(texture);
    *uniforms = IsLinear(format) ? s.LinearImageUniforms : s.ImageUniforms;
    if (WithoutSrgb(format) != format)
        nvn.TextureViewSetFormat(&view, WithoutSrgb(format));
    if (image & 1)
    {
        int r, g, b, a;
        nvn.TextureGetSwizzle(texture, &r, &g, &b, &a);
        nvn.TextureViewSetSwizzle(&view, r, g, b, NvnSwizzle_One);
    }
    nvn.TexturePoolRegisterTexture(&s.TextureIds, id, texture, &view);
    return nullptr;
}

const char* ImGui_ImplNvn_RenderDrawData(const ImDrawData* draw_data)
{
    auto& s = g_State;
    s.IsEmpty = s.HasImages = false;
    s.DrawCommands.resize(0);
    const uint32_t index = ++s.LastDrawing % FrameCount;
    s.Free = Reserve(s.Drawings, index, ImMin(GetDrawingSize(draw_data), s.Drawings.Memory.Size));
    // to -1 to 1, with 1 at the top
    Projection* projection = (Projection*)Allocate(sizeof(Projection));
    *projection = { ImVec2(2 / s.Size.x, -2 / s.Size.y), ImVec2(-1, 1) };
    s.Projection = AddressOf(projection);
    s.ImageUniforms = AddUniforms(s.ImageEncoding);
    s.LinearImageUniforms = AddUniforms({ s.ImageEncoding.Curve - 1, s.ImageEncoding.Scale, s.ImageEncoding.IsPq });
    if (const char* error = UpdateTextures(*draw_data->Textures))
        return error;

    const char* image_error = nullptr;
    static ImVector<Vertex> vertices; // the gpu's memory is slow to read
    const float scale = s.Size.y / 720;
    // hdr10 takes a while, and a picture only has a few colors. it starts with a black one that can't be seen
    EncodedColor colors[256] = {};
    const ImVec4& window = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    for (const ImDrawList* list : draw_data->CmdLists)
    {
        vertices.resize(list->VtxBuffer.Size);
        for (int i = 0; i < vertices.Size; i++)
        {
            const ImDrawVert& in = list->VtxBuffer[i];
            EncodedColor& color = colors[in.col * 0x9E3779B1u >> 24];
            if (color.Color != in.col)
            {
                color.Color = in.col;
                EncodeForBlending(color, window);
            }
            const uint16_t (&encoded)[4] = color.Encoded;
            vertices[i] = { in.pos * scale, in.uv, { encoded[0], encoded[1], encoded[2], encoded[3] } };
        }
        char* gpu_vertices = Allocate(vertices.size_in_bytes());
        char* gpu_indices = Allocate(list->IdxBuffer.size_in_bytes());
        if (gpu_vertices == nullptr || gpu_indices == nullptr || s.DrawCommands.Size + list->CmdBuffer.Size > MaxCommands)
            return "there is too much to draw";
        for (const ImDrawCmd& cmd : list->CmdBuffer)
        {
            if (cmd.UserCallback != nullptr || cmd.ElemCount == 0 || cmd.GetTexID() == ImTextureID_Invalid)
                continue;
            const ImTextureData* tex = cmd.TexRef._TexData;
            const int id = tex == nullptr ? FirstImageId + index * MaxCommands + s.DrawCommands.Size : FirstId + (int)tex->TexID - 1;
            uint64_t image_uniforms = 0;
            if (tex == nullptr)
            {
                if (const char* error = RegisterImage(id, cmd.GetTexID(), &image_uniforms))
                {
                    image_error = error;
                    continue;
                }
                UseImageColors(vertices.Data + cmd.VtxOffset, list, cmd);
                s.HasImages = true;
            }
            else
                AlignLetters(vertices.Data + cmd.VtxOffset, list, cmd, ImVec2((float)tex->Width, (float)tex->Height));
            s.DrawCommands.push_back({ cmd.ClipRect, id, image_uniforms, AddressOf(gpu_vertices),
                                       AddressOf(gpu_indices) + cmd.IdxOffset * sizeof(ImDrawIdx), vertices.Size, (int)cmd.ElemCount, (int)cmd.VtxOffset });
        }
        memcpy(gpu_vertices, vertices.Data, vertices.size_in_bytes());
        memcpy(gpu_indices, list->IdxBuffer.Data, list->IdxBuffer.size_in_bytes());
    }
    return image_error;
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
    const NvnProgram* program = nullptr;
    int texture = 0;
    uint64_t vertices = 0, image_uniforms = 0;
    for (const DrawCommand& cmd : s.DrawCommands)
    {
        const int x0 = get_x(cmd.ClipRect.x), x1 = get_x(cmd.ClipRect.z), y0 = get_y(cmd.ClipRect.y), y1 = get_y(cmd.ClipRect.w);
        if (x0 >= x1 || y0 >= y1)
            continue;
        nvn.CommandBufferSetScissor(&s.Commands, s.View.X + x0, s.View.Y + (s.IsFlipped ? s.View.Height - y1 : y0), x1 - x0, y1 - y0);
        const NvnProgram* new_program = cmd.ImageUniforms != 0 ? &s.ImageProgram : &s.Program;
        if (new_program != program)
            nvn.CommandBufferBindProgram(&s.Commands, new_program, NvnStageBits_Graphics);
        if (cmd.ImageUniforms != 0 && cmd.ImageUniforms != image_uniforms)
        {
            nvn.CommandBufferBindUniformBuffer(&s.Commands, NvnStage_Fragment, 0, cmd.ImageUniforms, Alignment);
            image_uniforms = cmd.ImageUniforms;
        }
        if (cmd.TextureId != texture)
            nvn.CommandBufferBindTexture(&s.Commands, NvnStage_Fragment, 0, nvn.DeviceGetTextureHandle(s.Device, cmd.TextureId, FirstId));
        if (cmd.Vertices != vertices)
            nvn.CommandBufferBindVertexBuffer(&s.Commands, 0, cmd.Vertices, cmd.VertexCount * sizeof(Vertex));
        program = new_program;
        texture = cmd.TextureId;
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
    const Space memory = Reserve(s.Recordings, number, FirstCommandSize + s.DrawCommands.Size * CommandSize);
    s.Recordings.Parts[number % FrameCount].LastFrame = number;
    nvn.CommandBufferAddCommandMemory(&s.Commands, &s.Pool, OffsetOf(memory.Start), memory.Size);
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
    if (!s.IsChecked || (s.HasImages && !s.AreImagesChecked))
    {
        NvnQueueError error;
        s.IsBroken = nvn.SyncWait(&frame.Done, 1000000000) >= NvnSyncWaitResult_TimedOut || nvn.QueueGetError(&s.Queue, &error) != 0;
        if (s.IsBroken)
            return BrokenError;
        s.IsChecked = true;
        s.AreImagesChecked |= s.HasImages;
    }
    nvn.QueueWaitSync(game_queue, &frame.Done);
    frame.Number = number;
    frame.IsBusy = true;
    s.Drawings.Parts[s.LastDrawing % FrameCount].LastFrame = number;
    return nullptr;
}
