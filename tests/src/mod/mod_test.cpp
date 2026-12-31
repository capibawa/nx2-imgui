// plays a game on a pc that draws with a fake nvn, and shows windows in it

#include "nx2-imgui/links.h"
#include "nx2-imgui/mod.h"
#include "../../check.h"
#include "draw.h"
#include "imgui.h"
#include "imgui_impl_nvn_shaders.h"
#include "nvn.h"
#include "nx2-imgui/overlay.h"
#include "stack.h"
#include <elf.h>
#include <algorithm>
#include <cmath>
#include <deque>
#include <functional>
#include <set>
#include <string.h>
#include <string>
#include <switch.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

static constexpr u32 Background = 0xFF204060, WindowColor = 0xFF3264C8; // the red byte is the lowest
static constexpr u64 BothSticks = HidNpadButton_StickL | HidNpadButton_StickR;

// ---- nvn. its objects start with a pointer or a number of ours

struct FakeTexture
{
    int              Format, Width, Height;
    std::vector<u64> Pixels;
    int              Swizzle[4] = { 2, 3, 4, 5 };
    ptrdiff_t        Offset;
    bool             IsShown; // after the game drew it
    int              Target = NvnTextureTarget_2D;
};

struct FakeView
{
    int  Format, Target, Layers;
    bool HasSwizzle;
    int  Swizzle[4];
};

// what the gpu reads
struct FakeDescriptor
{
    const FakeTexture* Texture;
    int                Format, Target;
    s8                 Swizzle[4];
};
static_assert(sizeof(FakeDescriptor) <= 32);

// from its start to its end
using FakeMemory = std::pair<ptrdiff_t, ptrdiff_t>;

struct FakeCommands
{
    std::vector<std::function<void()>> Recorded;
    FakeMemory Memory;
};

// work of the gpu. some has to wait until other work is done
struct FakeWork
{
    std::function<void()> Run;
    int                   WaitFor;
};

enum { Queue_Game, Queue_Ours, Queue_Count };

static struct
{
    int     Origin = 1; // upper left
    NvnRect Crop;
    bool    IsSlow; // the gpu only does something when it's waited for
    bool    IsBroken; // it can't run our shaders
    int     Uploads, Presented, BlurredLetters;
    std::vector<u64>* Shown; // hashes of the pictures, if they are wanted
    NvnDevice* Device;  // of the objects that nvn has
    int     Objects;
    const NvnQueue* OurQueue;
    std::deque<FakeWork> Work[Queue_Count], NotFlushed[Queue_Count];
    std::deque<bool>     IsDone; // for each fence
    std::multiset<FakeMemory> BusyMemory; // of commands that the gpu still has to run
    std::set<const FakeTexture*> Textures; // ours
    FakeMemory           PoolMemory;
    size_t               QueueSize = 0x57123;
} g_Fake;

static void UseDevice(NvnDevice* device, int count)
{
    if (device == nullptr || (g_Fake.Objects > 0 && device != g_Fake.Device))
        Check(false, "all nvn objects have the same device");
    g_Fake.Device = device;
    g_Fake.Objects += count;
}

template <typename C> static bool IsFree(const C& used, FakeMemory memory)
{
    return std::none_of(used.begin(), used.end(), [&](const FakeMemory& other) { return memory.first < other.second && other.first < memory.second; });
}

static bool IsIdle() { return g_Fake.Work[Queue_Game].empty() && g_Fake.Work[Queue_Ours].empty(); }

// runs everything, or until a fence is done
static void RunGpu(int fence = -1)
{
    while (fence < 0 ? !IsIdle() : !g_Fake.IsDone[fence])
    {
        const auto run = [](int queue)
        {
            auto& work = g_Fake.Work[queue];
            if (work.empty() || (work.front().WaitFor >= 0 && !g_Fake.IsDone[work.front().WaitFor]))
                return false;
            if (work.front().Run)
                work.front().Run();
            work.pop_front();
            return true;
        };
        // any queue can be faster
        const int first = g_Fake.Presented % Queue_Count;
        if (!run(first) && !run(Queue_Count - 1 - first))
            return Check(false, "the gpu never waits forever");
    }
}

template <typename T, typename O> static T*& Get(O* object) { return *(T**)object; }
template <typename T, typename O> static T* Get(const O* object) { return *(T* const*)object; }

static int GetQueue(const NvnQueue* queue) { return queue == g_Fake.OurQueue ? Queue_Ours : Queue_Game; }
static void AddWork(int queue, std::function<void()> run, int wait_for = -1) { g_Fake.NotFlushed[queue].push_back({ std::move(run), wait_for }); }

static void DeviceFinalize(NvnDevice*) {}
static int DeviceGetWindowOriginMode(const NvnDevice*) { return g_Fake.Origin; }
static uint64_t DeviceGetTextureHandle(const NvnDevice*, int texture, int sampler) { return (u64)sampler << 20 | texture; }
static void WindowBuilderSetDevice(NvnWindowBuilder*, NvnDevice*) {}
static void WindowBuilderSetTextures(NvnWindowBuilder*, int, const NvnTexture* const*) {}
static u8 WindowInitialize(NvnWindow*, const NvnWindowBuilder*) { return 1; }
static void WindowGetCrop(const NvnWindow*, NvnRect* out) { *out = g_Fake.Crop; }
// a builder has the device in its second word
static void QueueBuilderSetDevice(NvnQueueBuilder* builder, NvnDevice* device) { ((NvnDevice**)builder)[1] = device; }
static void QueueBuilderSetDefaults(NvnQueueBuilder* builder) { *builder = {}; }
static void QueueBuilderSetFlags(NvnQueueBuilder*, int) {}
static size_t QueueBuilderGetQueueMemorySize(const NvnQueueBuilder*) { return g_Fake.QueueSize; }
static void QueueBuilderSetQueueMemory(NvnQueueBuilder*, void* memory, size_t size)
{
    const ptrdiff_t start = (ptrdiff_t)memory;
    Check(start % 0x1000 == 0 && size == g_Fake.QueueSize, "gives the queue the memory it needs");
    Check(IsFree(std::vector{ g_Fake.PoolMemory }, { start, start + size }), "and nothing else uses it");
}
static uint8_t QueueInitialize(NvnQueue* queue, const NvnQueueBuilder* builder)
{
    UseDevice(((NvnDevice* const*)builder)[1], 1);
    g_Fake.OurQueue = queue;
    return 1;
}
static void QueueFlush(NvnQueue* queue)
{
    auto& from = g_Fake.NotFlushed[GetQueue(queue)];
    auto& to = g_Fake.Work[GetQueue(queue)];
    to.insert(to.end(), from.begin(), from.end());
    from.clear();
}
static void QueueFinalize(NvnQueue* queue)
{
    QueueFlush(queue);
    RunGpu();
    g_Fake.OurQueue = nullptr;
    g_Fake.Objects--;
}
static void QueuePresentTexture(NvnQueue*, NvnWindow*, int); // below, as it needs the game's pictures
static void QueueSubmitCommands(NvnQueue* queue, int, const uint64_t* commands)
{
    if (GetQueue(queue) != Queue_Ours)
        Check(false, "the game's queue stays as it is");
    for (const auto& command : ((FakeCommands*)commands[0])->Recorded)
        AddWork(Queue_Ours, command);
    const FakeMemory memory = ((FakeCommands*)commands[0])->Memory;
    g_Fake.BusyMemory.insert(memory);
    AddWork(Queue_Ours, [=] { g_Fake.BusyMemory.erase(g_Fake.BusyMemory.find(memory)); });
}
// a sync has the number of its last fence, from 1
static void QueueFenceSync(NvnQueue* queue, NvnSync* sync, int, int)
{
    const int fence = (int)g_Fake.IsDone.size();
    g_Fake.IsDone.push_back(false);
    *(int*)sync = fence + 1;
    AddWork(GetQueue(queue), [=] { g_Fake.IsDone[fence] = true; });
}
static uint8_t QueueWaitSync(NvnQueue* queue, const NvnSync* sync)
{
    const int fence = *(const int*)sync - 1;
    if (fence >= 0)
        AddWork(GetQueue(queue), nullptr, fence);
    return fence >= 0;
}
static uint8_t SyncInitialize(NvnSync* sync, NvnDevice* device) { *(int*)sync = 0; UseDevice(device, 1); return 1; }
static void SyncFinalize(NvnSync*) { g_Fake.Objects--; }
static int QueueGetError(NvnQueue*, NvnQueueError*) { return g_Fake.IsBroken ? 4 : 0; }
static int SyncWait(const NvnSync* sync, uint64_t)
{
    const int fence = *(const int*)sync - 1;
    // the real one would fail
    if (fence < 0)
        Check(false, "only waits for work that was sent");
    else
        RunGpu(fence);
    return 0;
}
static void MemoryPoolBuilderSetDevice(NvnMemoryPoolBuilder* builder, NvnDevice* device) { ((NvnDevice**)builder)[1] = device; }
static void MemoryPoolBuilderSetDefaults(NvnMemoryPoolBuilder* builder) { *builder = {}; }
static void MemoryPoolBuilderSetFlags(NvnMemoryPoolBuilder*, int) {}
static void MemoryPoolBuilderSetStorage(NvnMemoryPoolBuilder* builder, void* memory, size_t size)
{
    Check((uintptr_t)memory % 0x1000 == 0 && size % 0x1000 == 0, "gives nvn whole pages");
    Get<char>(builder) = (char*)memory;
    g_Fake.PoolMemory = { (ptrdiff_t)memory, (ptrdiff_t)memory + size };
}
static uint8_t MemoryPoolInitialize(NvnMemoryPool* pool, const NvnMemoryPoolBuilder* builder)
{
    UseDevice(((NvnDevice* const*)builder)[1], 1);
    Get<char>(pool) = Get<char>(builder);
    return 1;
}
static void MemoryPoolFinalize(NvnMemoryPool*) { g_Fake.Objects--; }
static uint64_t MemoryPoolGetBufferAddress(const NvnMemoryPool* pool) { return (uint64_t)Get<char>(pool); }
static uint8_t ProgramInitialize(NvnProgram*, NvnDevice* device) { UseDevice(device, 1); return 1; }
static void ProgramFinalize(NvnProgram*) { g_Fake.Objects--; }
static uint8_t ProgramSetShaders(NvnProgram* program, int count, const NvnShader* shaders)
{
    bool is_right = count == 2;
    // the code is at the end of the file
    const u32 image_size = ((const u32*)image_fsh_dksh)[3];
    const bool is_image = shaders[1].Control->TotalSize == image_size;
    if (is_image)
        is_right &= memcmp((const void*)shaders[1].Address, image_fsh_dksh + sizeof(image_fsh_dksh) - image_size, image_size) == 0;
    *(bool*)program = is_image;
    for (int i = 0; i < count; i++)
    {
        // what nvn refuses, and the start of a shader's header: its version and stage
        const u8* bytes = (const u8*)shaders[i].Control;
        const u32* words = (const u32*)bytes;
        const u32 header = *(const u32*)shaders[i].Address;
        is_right &= (uintptr_t)bytes % 8 == 0 && words[1] == 0xC9 && words[2] == 0 && words[3] == 0xE0170 && bytes[0x56] == i &&
                    words[0x44 / 4] == (i == 1 && is_image ? image_size : 0x200) && words[0x4C / 4] == 24 && shaders[i].Address % 0x100 == 0 && (header >> 10 & 0xF) == (i == 0 ? 1 : 5);
    }
    Check(is_right, "describes both shaders");
    return is_right;
}
static void TextureBuilderSetDevice(NvnTextureBuilder* builder, NvnDevice* device) { ((NvnDevice**)builder)[1] = device; }
static void TextureBuilderSetDefaults(NvnTextureBuilder* builder)
{
    *builder = {};
    Get<FakeTexture>(builder) = new FakeTexture;
}
static void TextureBuilderSetTarget(NvnTextureBuilder*, int) {}
static void TextureBuilderSetFormat(NvnTextureBuilder* builder, int format) { Get<FakeTexture>(builder)->Format = format; }
static void TextureBuilderSetSize2D(NvnTextureBuilder* builder, int width, int height)
{
    Get<FakeTexture>(builder)->Width = width;
    Get<FakeTexture>(builder)->Height = height;
}
static void TextureBuilderSetSwizzle(NvnTextureBuilder* builder, int r, int g, int b, int a)
{
    const int swizzle[] = { r, g, b, a };
    std::copy_n(swizzle, 4, Get<FakeTexture>(builder)->Swizzle);
}
static size_t GetStorageSize(const FakeTexture* tex) { return (size_t)tex->Width * ((tex->Height + 127) & ~127); }
static size_t TextureBuilderGetStorageSize(const NvnTextureBuilder* builder)
{
    const FakeTexture* tex = Get<FakeTexture>(builder);
    Check(tex->Format == NvnFormat_R8, "the font only has alpha");
    return GetStorageSize(tex);
}
static FakeMemory GetMemory(const FakeTexture* tex) { return { tex->Offset, tex->Offset + (ptrdiff_t)GetStorageSize(tex) }; }
static void TextureBuilderSetStorage(NvnTextureBuilder* builder, NvnMemoryPool*, ptrdiff_t offset)
{
    Get<FakeTexture>(builder)->Offset = offset;
    if (offset % 0x200 != 0)
        Check(false, "textures have the right alignment");
}
static uint8_t TextureInitialize(NvnTexture* tex, const NvnTextureBuilder* builder)
{
    UseDevice(((NvnDevice* const*)builder)[1], 1);
    FakeTexture* fake = Get<FakeTexture>(builder);
    std::vector<FakeMemory> used;
    for (const FakeTexture* other : g_Fake.Textures)
        used.push_back(GetMemory(other));
    if (!IsFree(used, GetMemory(fake)))
        Check(false, "textures have memory of their own");
    g_Fake.Textures.insert(fake);
    fake->Pixels.assign((size_t)fake->Width * fake->Height, 0);
    Get<FakeTexture>(tex) = fake;
    return 1;
}
static void TextureFinalize(NvnTexture* tex)
{
    g_Fake.Textures.erase(Get<FakeTexture>(tex));
    delete Get<FakeTexture>(tex);
    g_Fake.Objects--;
}
static int TextureGetWidth(const NvnTexture* tex) { return Get<FakeTexture>(tex)->Width; }
static int TextureGetHeight(const NvnTexture* tex) { return Get<FakeTexture>(tex)->Height; }
static int TextureGetFormat(const NvnTexture* tex) { return Get<FakeTexture>(tex)->Format; }
static int TextureGetTarget(const NvnTexture* tex) { return Get<FakeTexture>(tex)->Target; }
static void TextureGetSwizzle(const NvnTexture* tex, int* r, int* g, int* b, int* a)
{
    const int (&swizzle)[4] = Get<FakeTexture>(tex)->Swizzle;
    *r = swizzle[0], *g = swizzle[1], *b = swizzle[2], *a = swizzle[3];
}
static void TextureViewSetDefaults(NvnTextureView* view) { *(FakeView*)view = {}; }
static void TextureViewSetFormat(NvnTextureView* view, int format) { ((FakeView*)view)->Format = format; }
static void TextureViewSetTarget(NvnTextureView* view, int target) { ((FakeView*)view)->Target = target; }
static void TextureViewSetLayers(NvnTextureView* view, int, int count) { ((FakeView*)view)->Layers = count; }
static void TextureViewSetSwizzle(NvnTextureView* view, int r, int g, int b, int a)
{
    ((FakeView*)view)->HasSwizzle = true;
    const int swizzle[] = { r, g, b, a };
    std::copy_n(swizzle, 4, ((FakeView*)view)->Swizzle);
}

// these are in our memory, 32 bytes for each
static char* GetDescriptor(const void* pool, int id)
{
    if (id < 256 || id >= ((const int*)pool)[2])
        Check(false, "only uses ids that aren't nvn's");
    return *(char* const*)pool + id * 32;
}
template <typename P> static uint8_t MakePool(P* pool, const NvnMemoryPool* memory, ptrdiff_t offset, int count)
{
    Get<char>(pool) = Get<char>(memory) + offset;
    ((int*)pool)[2] = count;
    g_Fake.Objects++;
    return 1;
}
static uint8_t TexturePoolInitialize(NvnTexturePool* pool, const NvnMemoryPool* memory, ptrdiff_t offset, int count) { return MakePool(pool, memory, offset, count); }
static void TexturePoolFinalize(NvnTexturePool*) { g_Fake.Objects--; }
static void TexturePoolRegisterTexture(const NvnTexturePool* pool, int id, const NvnTexture* tex, const NvnTextureView* view)
{
    const FakeTexture* fake = Get<FakeTexture>(tex);
    const FakeView v = view != nullptr ? *(const FakeView*)view : FakeView{};
    FakeDescriptor out = { fake, v.Format != 0 ? v.Format : fake->Format, v.Target != 0 ? v.Target : fake->Target };
    std::copy_n(v.HasSwizzle ? v.Swizzle : fake->Swizzle, 4, out.Swizzle);
    memcpy(GetDescriptor(pool, id), &out, sizeof(out));
}
static void SamplerBuilderSetDevice(NvnSamplerBuilder* builder, NvnDevice* device) { ((NvnDevice**)builder)[1] = device; }
static void SamplerBuilderSetDefaults(NvnSamplerBuilder* builder) { *builder = {}; }
static void SamplerBuilderSetMinMagFilter(NvnSamplerBuilder*, int, int) {}
static void SamplerBuilderSetWrapMode(NvnSamplerBuilder*, int, int, int) {}
static uint8_t SamplerInitialize(NvnSampler*, const NvnSamplerBuilder* builder) { UseDevice(((NvnDevice* const*)builder)[1], 1); return 1; }
static void SamplerFinalize(NvnSampler*) { g_Fake.Objects--; }
static uint8_t SamplerPoolInitialize(NvnSamplerPool* pool, const NvnMemoryPool* memory, ptrdiff_t offset, int count) { return MakePool(pool, memory, offset, count); }
static void SamplerPoolFinalize(NvnSamplerPool*) { g_Fake.Objects--; }
static void SamplerPoolRegisterSampler(const NvnSamplerPool* pool, int id, const NvnSampler*) { *(int*)GetDescriptor(pool, id) = 0x5A5A; }

static void PolygonStateSetDefaults(NvnPolygonState*) {}
static void ColorStateSetDefaults(NvnColorState* state) { *(bool*)state = false; }
static void ColorStateSetBlendEnable(NvnColorState* state, int, uint8_t enable) { *(bool*)state = enable; }
static void ChannelMaskStateSetDefaults(NvnChannelMaskState*) {}
static void DepthStencilStateSetDefaults(NvnDepthStencilState*) {}
static void BlendStateSetDefaults(NvnBlendState*) {}
static void BlendStateSetBlendFunc(NvnBlendState*, int src, int dst, int src_alpha, int dst_alpha)
{
    Check(src == NvnBlend_SrcAlpha && dst == NvnBlend_OneMinusSrcAlpha && src_alpha == NvnBlend_One && dst_alpha == NvnBlend_OneMinusSrcAlpha, "blends as imgui wants");
}
static void MultisampleStateSetDefaults(NvnMultisampleState*) {}
static void VertexAttribStateSetDefaults(NvnVertexAttribState* state) { state->Data = 0; }
static void VertexAttribStateSetFormat(NvnVertexAttribState* state, int format, ptrdiff_t offset) { state->Data = (u32)format << 16 | (u32)offset; }
static void VertexStreamStateSetDefaults(NvnVertexStreamState* state) { *state = {}; }
static void VertexStreamStateSetStride(NvnVertexStreamState* state, ptrdiff_t stride) { state->Data[0] = (u32)stride; }

static uint8_t CommandBufferInitialize(NvnCommandBuffer* commands, NvnDevice* device)
{
    UseDevice(device, 1);
    Get<FakeCommands>(commands) = new FakeCommands;
    return 1;
}
static void CommandBufferFinalize(NvnCommandBuffer* commands) { delete Get<FakeCommands>(commands); g_Fake.Objects--; }
static void CommandBufferAddCommandMemory(NvnCommandBuffer* commands, const NvnMemoryPool*, ptrdiff_t offset, size_t size)
{
    const FakeMemory memory = { offset, offset + size };
    if (!IsFree(g_Fake.BusyMemory, memory))
        Check(false, "commands stay as they are until the gpu is done with them");
    Get<FakeCommands>(commands)->Memory = memory;
}
static void CommandBufferAddControlMemory(NvnCommandBuffer*, void*, size_t) {}
static void CommandBufferBeginRecording(NvnCommandBuffer* commands) { Get<FakeCommands>(commands)->Recorded.clear(); }
static uint64_t CommandBufferEndRecording(NvnCommandBuffer* commands) { return (uint64_t)Get<FakeCommands>(commands); }
static void CommandBufferBarrier(NvnCommandBuffer*, int) {}

static bool IsInside(const NvnRect& rect, const FakeTexture* tex)
{
    return rect.X >= 0 && rect.Y >= 0 && rect.Width > 0 && rect.Height > 0 && rect.X + rect.Width <= tex->Width && rect.Y + rect.Height <= tex->Height;
}

template <typename F> static void Record(NvnCommandBuffer* commands, F&& run) { Get<FakeCommands>(commands)->Recorded.push_back(run); }

static void CommandBufferCopyBufferToTexture(NvnCommandBuffer* commands, uint64_t address, const NvnTexture* to, const NvnTextureView*, const NvnCopyRegion* region, int)
{
    g_Fake.Uploads++;
    Record(commands, [=, tex = Get<FakeTexture>(to), region = *region]
    {
        if (!IsInside({ region.X, region.Y, region.Width, region.Height }, tex))
            return Check(false, "uploads are inside of the texture");
        for (int y = 0; y < region.Height; y++)
            for (int x = 0; x < region.Width; x++)
                tex->Pixels[(size_t)(region.Y + y) * tex->Width + region.X + x] = ((const u8*)address)[(size_t)y * region.Width + x];
    });
}

// what our commands set. it does what our shaders do
static struct
{
    FakeTexture*         Target;
    int                  Format; // of the target's view
    NvnRect              Viewport, Scissor;
    NvnTexturePool       Textures;
    NvnSamplerPool       Samplers;
    u64                  Handle;
    bool                 HasBlend, HasProgram, IsImage;
    NvnVertexAttribState Attributes[3];
    u32                  Stride;
    const char*          Vertices;
    const float          *Uniforms, *ImageUniforms;
} g_Gpu;

static float ToFloat(u16 half) { return half == 0 ? 0 : ldexpf(1024 + (half & 0x3FF), (half >> 10) - 25); }
static u16 ToHalf(float v)
{
    int exponent;
    const float fraction = frexpf(v, &exponent);
    return v < 1.0f / (1 << 14) ? 0 : (u16)lroundf(ldexpf((float)(exponent + 13), 10) + fraction * 2048);
}

// how many bits each color has, and where the first is
struct FakeLayout { int Bits[4], At[4]; };
static FakeLayout GetLayout(int format)
{
    switch (format)
    {
        case NvnFormat_RGBA8:   return { { 8, 8, 8, 8 }, { 0, 8, 16, 24 } };
        case NvnFormat_BGRA8:   return { { 8, 8, 8, 8 }, { 16, 8, 0, 24 } };
        case NvnFormat_RGB10A2: return { { 10, 10, 10, 2 }, { 0, 10, 20, 30 } };
        case NvnFormat_RGBA16F: return { { 16, 16, 16, 16 }, { 0, 16, 32, 48 } };
        default:                Check(false, "draws in a format that keeps the colors"); return {};
    }
}

static void BlendPixel(u64& pixel, const FakeLayout& layout, const float (&color)[4])
{
    u64 out = 0;
    for (int i = 0; i < 4; i++)
    {
        const u64 max = (1ull << layout.Bits[i]) - 1, old = pixel >> layout.At[i] & max;
        const float before = layout.Bits[i] == 16 ? ToFloat((u16)old) : (float)old / max;
        const float after = g_Gpu.HasBlend ? color[i] * (i == 3 ? 1 : color[3]) + before * (1 - color[3]) : color[i];
        out |= (layout.Bits[i] == 16 ? (u64)ToHalf(after) : (u64)lroundf(std::clamp(after, 0.0f, 1.0f) * max)) << layout.At[i];
    }
    pixel = out;
}

// with a linear filter
static float Sample(const FakeDescriptor& from, int channel, float u, float v)
{
    if (from.Swizzle[channel] == NvnSwizzle_One)
        return 1;
    const FakeTexture* tex = from.Texture;
    const int shift = (from.Swizzle[channel] - NvnSwizzle_Red) * 8;
    const float x = u * tex->Width - 0.5f, y = v * tex->Height - 0.5f, x0 = floorf(x), y0 = floorf(y);
    const auto at = [&](float px, float py)
    {
        return (tex->Pixels[(size_t)std::clamp((int)py, 0, tex->Height - 1) * tex->Width + std::clamp((int)px, 0, tex->Width - 1)] >> shift & 0xFF) / 255.0f;
    };
    return std::lerp(std::lerp(at(x0, y0), at(x0 + 1, y0), x - x0), std::lerp(at(x0, y0 + 1), at(x0 + 1, y0 + 1), x - x0), y - y0);
}

struct FakeVertex { float X, Y, U, V, Color[4]; };

static FakeVertex ReadVertex(int index)
{
    const auto& g = g_Gpu;
    const char* data = g.Vertices + (size_t)index * g.Stride;
    const auto get = [&](int attribute, int format)
    {
        if (g.Attributes[attribute].Data >> 16 != (u32)format)
            Check(false, "vertices have the right format");
        return data + (g.Attributes[attribute].Data & 0xFFFF);
    };
    const float* pos = (const float*)get(0, NvnFormat_RG32F), *uv = (const float*)get(1, NvnFormat_RG32F);
    const u16* color = (const u16*)get(2, NvnFormat_RGBA16F);
    // 1 is at the top, and the first row is at the bottom if the origin is there
    const float x = pos[0] * g.Uniforms[0] + g.Uniforms[2], y = (pos[1] * g.Uniforms[1] + g.Uniforms[3]) * (g_Fake.Origin == 0 ? 1 : -1);
    return { g.Viewport.X + (x + 1) / 2 * g.Viewport.Width, g.Viewport.Y + (y + 1) / 2 * g.Viewport.Height, uv[0], uv[1],
             { ToFloat(color[0]), ToFloat(color[1]), ToFloat(color[2]), ToFloat(color[3]) } };
}

static void DrawTriangle(const FakeDescriptor& tex, FakeVertex a, FakeVertex b, FakeVertex c)
{
    const auto& g = g_Gpu;
    const auto cross = [](const FakeVertex& p, const FakeVertex& q, double x, double y) { return (double)(q.X - p.X) * (y - p.Y) - (double)(q.Y - p.Y) * (x - p.X); };
    if (cross(a, b, c.X, c.Y) < 0)
        std::swap(b, c);
    const double area = cross(a, b, c.X, c.Y);
    if (area == 0)
        return;
    const int x0 = std::max(g.Scissor.X, (int)floorf(std::min({ a.X, b.X, c.X }))), x1 = std::min(g.Scissor.X + g.Scissor.Width, (int)ceilf(std::max({ a.X, b.X, c.X })));
    const int y0 = std::max(g.Scissor.Y, (int)floorf(std::min({ a.Y, b.Y, c.Y }))), y1 = std::min(g.Scissor.Y + g.Scissor.Height, (int)ceilf(std::max({ a.Y, b.Y, c.Y })));
    // pixels exactly on an edge belong to only one of two triangles
    const auto owns_edge = [](const FakeVertex& p, const FakeVertex& q) { return q.Y < p.Y || (q.Y == p.Y && q.X > p.X); };
    const bool owns_a = owns_edge(b, c), owns_b = owns_edge(c, a), owns_c = owns_edge(a, b);
    const FakeLayout layout = GetLayout(g.Format);
    const auto get_color = [&](double wa, double wb, double wc, float (&out)[4])
    {
        const auto mix = [&](float va, float vb, float vc) { return (float)((va * wa + vb * wb + vc * wc) / area); };
        const float u = mix(a.U, b.U, c.U), v = mix(a.V, b.V, c.V);
        for (int i = 0; i < 4; i++)
            out[i] = mix(a.Color[i], b.Color[i], c.Color[i]) * Sample(tex, i, u, v);
        // image_fsh.glsl
        for (int i = 0; i < 3 && g.IsImage; i++)
        {
            if (g.ImageUniforms[0] > 0)
                out[i] = out[i] <= 0.04045f ? out[i] / 12.92f : powf((out[i] + 0.055f) / 1.055f, 2.4f);
            else if (g.ImageUniforms[0] < 0)
                out[i] = out[i] <= 0.0031308f ? out[i] * 12.92f : 1.055f * powf(out[i], 1 / 2.4f) - 0.055f;
            out[i] *= g.ImageUniforms[1];
        }
        if (g.IsImage && g.ImageUniforms[2] != 0)
        {
            static constexpr float to_hdr10[3][3] = { { 0.6274f, 0.3293f, 0.0433f }, { 0.0691f, 0.9195f, 0.0114f }, { 0.0164f, 0.0880f, 0.8956f } };
            const float r = out[0], g = out[1], b = out[2];
            for (int i = 0; i < 3; i++)
            {
                const float y = powf(to_hdr10[i][0] * r + to_hdr10[i][1] * g + to_hdr10[i][2] * b, 0.1593017578125f);
                out[i] = powf((0.8359375f + 18.8515625f * y) / (1 + 18.6875f * y), 78.84375f);
            }
        }
    };
    // most of the pixels are in boxes, and this has to be quick
    const auto is_same = [](const FakeVertex& p, const FakeVertex& q) { return memcmp(&p.U, &q.U, sizeof(p) - offsetof(FakeVertex, U)) == 0; };
    const bool is_flat = is_same(a, b) && is_same(a, c);
    float color[4];
    get_color(area, 0, 0, color);
    const bool is_opaque = is_flat && color[3] == 1;
    u64 opaque = 0;
    if (is_opaque)
        BlendPixel(opaque, layout, color);
    for (int y = y0; y < y1; y++)
    {
        u64* row = g.Target->Pixels.data() + (size_t)y * g.Target->Width;
        double wa = cross(b, c, x0 + 0.5, y + 0.5), wb = cross(c, a, x0 + 0.5, y + 0.5), wc = cross(a, b, x0 + 0.5, y + 0.5);
        for (int x = x0; x < x1; x++, wa -= c.Y - b.Y, wb -= a.Y - c.Y, wc -= b.Y - a.Y)
        {
            if (wa < 0 || wb < 0 || wc < 0 || (wa == 0 && !owns_a) || (wb == 0 && !owns_b) || (wc == 0 && !owns_c))
                continue;
            if (is_opaque)
            {
                row[x] = opaque;
                continue;
            }
            if (!is_flat)
                get_color(wa, wb, wc, color);
            BlendPixel(row[x], layout, color);
        }
    }
}

// letters have the size of pixels
static void CheckLetter(const FakeTexture* tex, const FakeVertex& a, const FakeVertex& c)
{
    const auto is_one = [](float pos, float uv) { return fabsf(uv) > 1 && fabsf(fabsf(pos) - fabsf(uv)) < 0.01f; };
    const auto is_between = [](float v) { return fabsf(v - roundf(v)) > 0.01f; };
    if (is_one(c.X - a.X, (c.U - a.U) * tex->Width) && is_one(c.Y - a.Y, (c.V - a.V) * tex->Height) && (is_between(a.X) || is_between(a.Y)))
        g_Fake.BlurredLetters++;
}

static void DrawTriangles(int count, const u16* indices, int first_vertex)
{
    const auto& g = g_Gpu;
    if (g.Target->IsShown)
        return Check(false, "draws after the game, and before the picture is shown");
    if (!g.HasProgram || !IsInside(g.Scissor, g.Target) || !IsInside(g.Viewport, g.Target))
        return Check(false, "draws inside of the picture");
    if (*(const int*)GetDescriptor(&g.Samplers, (int)(g.Handle >> 20)) != 0x5A5A)
        return Check(false, "draws with a sampler");
    FakeDescriptor tex;
    memcpy(&tex, GetDescriptor(&g.Textures, (int)(g.Handle & 0xFFFFF)), sizeof(tex));
    if (tex.Target != NvnTextureTarget_2D || tex.Format == NvnFormat_RGBA8_SRGB || g.IsImage != (tex.Format != NvnFormat_R8))
        return Check(false, "reads textures as they are, with the right shader");
    for (int i = 0; i < count; i += 3)
    {
        const FakeVertex a = ReadVertex(first_vertex + indices[i]), b = ReadVertex(first_vertex + indices[i + 1]), c = ReadVertex(first_vertex + indices[i + 2]);
        CheckLetter(tex.Texture, a, c);
        DrawTriangle(tex, a, b, c);
    }
}

static void CommandBufferSetTexturePool(NvnCommandBuffer* commands, const NvnTexturePool* pool) { Record(commands, [pool = *pool] { g_Gpu.Textures = pool; }); }
static void CommandBufferSetSamplerPool(NvnCommandBuffer* commands, const NvnSamplerPool* pool) { Record(commands, [pool = *pool] { g_Gpu.Samplers = pool; }); }
static void CommandBufferSetRenderTargets(NvnCommandBuffer* commands, int, const NvnTexture* const* textures, const NvnTextureView* const* views,
                                          const NvnTexture*, const NvnTextureView*)
{
    Record(commands, [tex = Get<FakeTexture>(textures[0]), format = *(const int*)views[0]] { g_Gpu.Target = tex; g_Gpu.Format = format; });
}
static void CommandBufferSetViewport(NvnCommandBuffer* commands, int x, int y, int width, int height)
{
    Record(commands, [=] { g_Gpu.Viewport = { x, y, width, height }; });
}
static void CommandBufferSetScissor(NvnCommandBuffer* commands, int x, int y, int width, int height)
{
    Record(commands, [=] { g_Gpu.Scissor = { x, y, width, height }; });
}
static void CommandBufferBindProgram(NvnCommandBuffer* commands, const NvnProgram* program, int stages)
{
    Record(commands, [=, is_image = *(const bool*)program] { g_Gpu.HasProgram = stages == 3; g_Gpu.IsImage = is_image; });
}
static void CommandBufferBindPolygonState(NvnCommandBuffer*, const NvnPolygonState*) {}
static void CommandBufferBindColorState(NvnCommandBuffer* commands, const NvnColorState* state) { Record(commands, [on = *(const bool*)state] { g_Gpu.HasBlend = on; }); }
static void CommandBufferBindChannelMaskState(NvnCommandBuffer*, const NvnChannelMaskState*) {}
static void CommandBufferBindDepthStencilState(NvnCommandBuffer*, const NvnDepthStencilState*) {}
static void CommandBufferBindBlendState(NvnCommandBuffer*, const NvnBlendState*) {}
static void CommandBufferBindMultisampleState(NvnCommandBuffer*, const NvnMultisampleState*) {}
static void CommandBufferBindVertexAttribState(NvnCommandBuffer* commands, int, const NvnVertexAttribState* states)
{
    Record(commands, [a = states[0], b = states[1], c = states[2]] { g_Gpu.Attributes[0] = a; g_Gpu.Attributes[1] = b; g_Gpu.Attributes[2] = c; });
}
static void CommandBufferBindVertexStreamState(NvnCommandBuffer* commands, int, const NvnVertexStreamState* state)
{
    Record(commands, [stride = state->Data[0]] { g_Gpu.Stride = stride; });
}
static void CommandBufferBindVertexBuffer(NvnCommandBuffer* commands, int, uint64_t address, size_t)
{
    Record(commands, [=] { g_Gpu.Vertices = (const char*)address; });
}
static void CommandBufferBindUniformBuffer(NvnCommandBuffer* commands, int stage, int index, uint64_t address, size_t size)
{
    if (index != 0 || address % 0x100 != 0 || size % 0x100 != 0)
        Check(false, "uniforms have the right alignment");
    Record(commands, [=] { (stage == NvnStage_Vertex ? g_Gpu.Uniforms : g_Gpu.ImageUniforms) = (const float*)address; });
}
static void CommandBufferBindTexture(NvnCommandBuffer* commands, int, int, uint64_t handle) { Record(commands, [=] { g_Gpu.Handle = handle; }); }
static void CommandBufferDrawElementsBaseVertex(NvnCommandBuffer* commands, int, int, int count, uint64_t indices, int first_vertex)
{
    Record(commands, [=] { DrawTriangles(count, (const u16*)indices, first_vertex); });
}

static void* FindFunction(const char* name)
{
#define FUNCTION(f) if (strcmp(name, "nvn" #f) == 0) return (void*)f;
#define NVN_FUNCTION(type, f, arguments) if (strcmp(name, "nvn" #f) == 0) return (void*)static_cast<type (*) arguments>(f);
    FUNCTION(DeviceFinalize)
    FUNCTION(WindowBuilderSetDevice)
    FUNCTION(WindowBuilderSetTextures)
    FUNCTION(WindowInitialize)
    FUNCTION(QueuePresentTexture)
    NVN_FUNCTIONS(NVN_FUNCTION)
#undef NVN_FUNCTION
#undef FUNCTION
    return nullptr;
}

static void* DeviceGetProcAddress(const NvnDevice*, const char* name) { return FindFunction(name); }
static void* BootstrapLoader(const char* name) { return strcmp(name, "nvnDeviceGetProcAddress") == 0 ? (void*)DeviceGetProcAddress : FindFunction(name); }

// ---- the console

static HidNpadCommonState g_Pad = { .attributes = HidNpadAttribute_IsConnected };
static u64 g_Ns;

static u64 GetNpadStates(HidNpadCommonState* states, int count, const u32& id)
{
    for (int i = 0; i < count; i++)
        states[i] = id == 0 ? g_Pad : HidNpadCommonState{};
    return count;
}

// in pixels of the range that was chosen last, as the console does it
static struct
{
    bool IsDown;
    int  X, Y; // 1280x720
    int  Width, Height, Starts;
} g_Touch;

static void InitializeTouchScreenRange(int width, int height)
{
    g_Touch.Width = width;
    g_Touch.Height = height;
    g_Touch.Starts++;
}
static void InitializeTouchScreen() { InitializeTouchScreenRange(1920, 1080); }

template <int N> struct TouchStates
{
    u64           SamplingNumber;
    s32           Count, Reserved;
    HidTouchState Touches[N];
};
template <int N> static int GetTouchScreenStates(TouchStates<N>* states, int count)
{
    if (g_Touch.Starts == 0)
        Check(false, "the touch screen is on before it's read");
    const HidTouchState touch = { .x = (u32)(g_Touch.X * g_Touch.Width / 1280), .y = (u32)(g_Touch.Y * g_Touch.Height / 720) };
    for (int i = 0; i < count; i++)
        states[i] = { .Count = g_Touch.IsDown, .Touches = { touch } };
    return count;
}
template <int N> static void GetTouchScreenState(TouchStates<N>* state) { GetTouchScreenStates<N>(state, 1); }
static int GetGestureStates(HidGestureState* states, int count)
{
    for (int i = 0; i < count; i++)
        states[i] = { .type = g_Touch.IsDown ? HidGestureType_Tap : HidGestureType_Idle, .point_count = g_Touch.IsDown };
    return count;
}

// the right joy-con 2 of the first player, in the hand of the left one
static struct
{
    bool IsConnected, IsOnSurface;
    int  X, Y; // 1280x720
    int  RangeX, RangeY, Wheel;
    int  Starts, Stops;
    void* Memory; // null while it's off
    Result StartError;
} g_Mouse;

static constexpr u64 MouseHandle = 0x700000005;

struct MouseState
{
    u64 DeltaTime, SamplingNumber;
    s32 X, Y, RangeX, RangeY, WheelY, WheelX;
    u32 Buttons, Flags;
};

static Result TryInitializeMouse(void* memory, size_t size, int width, int height, int)
{
    Check(g_Mouse.Memory == nullptr && size == 0xC000 && (u64)memory % 0x1000 == 0, "the mouse is only turned on once, with the right memory");
    if (g_Mouse.StartError != 0)
        return g_Mouse.StartError;
    g_Mouse.Memory = memory;
    g_Mouse.RangeX = width;
    g_Mouse.RangeY = height;
    g_Mouse.Starts++;
    return 0;
}
static void InitializeMouse(void* memory, size_t size, int width, int height) { TryInitializeMouse(memory, size, width, height, 0); }
static Result TryFinalizeMouse()
{
    g_Mouse.Memory = nullptr;
    g_Mouse.Stops++;
    return 0;
}
static void FinalizeMouse() { TryFinalizeMouse(); }
static void CheckMouseIsOn()
{
    if (g_Mouse.Memory == nullptr)
        Check(false, "the mouse is on before it's read");
}
static int GetMouseHandles(u64* handles, int count, u32 id)
{
    CheckMouseIsOn();
    if (!g_Mouse.IsConnected || id != 0 || count < 1)
        return 0;
    handles[0] = MouseHandle;
    return 1;
}
static bool GetMouseTypes(u32* types, u64 handle)
{
    CheckMouseIsOn();
    *types = 1 << 2;
    return handle == MouseHandle;
}
static bool GetMouseStates(int* out_count, MouseState* states, int count, u64 handle)
{
    CheckMouseIsOn();
    for (int i = 0; i < count; i++)
        states[i] = { .X = g_Mouse.X * g_Mouse.RangeX / 1280, .Y = g_Mouse.Y * g_Mouse.RangeY / 720, .RangeX = g_Mouse.RangeX, .RangeY = g_Mouse.RangeY,
            .WheelY = g_Mouse.Wheel, .WheelX = g_Mouse.Wheel, .Buttons = 1, .Flags = g_Mouse.IsOnSurface ? 3u : 1u };
    *out_count = count;
    return handle == MouseHandle;
}
static bool GetMouseState(MouseState* state, u64 handle)
{
    int count;
    return GetMouseStates(&count, state, 1, handle);
}
static int GetRawMouseStates(void*, int count, const void*) { return count; }

static int g_OperationMode;
static int GetOperationMode() { return g_OperationMode; }
static bool g_IsHdr;
static Result QueryDisplayHdrStatus(bool* on, u32*, u16*, const void*) { *on = g_IsHdr; return 0; }
static void Unrelated() {}

// the sdk's fonts, all of them are imgui's
static struct
{
    bool   IsLoaded;
    Result OpenError;
    int    Users, Handles; // that aren't given back
} g_Sdk;

static const ImFontConfig& GetFont()
{
    static ImFontAtlas* fonts = [] { ImFontAtlas* f = new ImFontAtlas; f->AddFontDefaultVector(); return f; }();
    return fonts->Sources[0];
}

static Result SmInitialize() { g_Sdk.Users++; return 0; }
static Result SmFinalize() { g_Sdk.Users--; return 0; }
static Result SmGetServiceHandle(Handle* out, const char* name, size_t size)
{
    Check(g_Sdk.Users == 1 && std::string(name, size) == "pl:u", "asks if the game can open the fonts");
    g_Sdk.Handles += g_Sdk.OpenError == 0;
    *out = 7;
    return g_Sdk.OpenError;
}
void serviceCreate(Service*, Handle handle) { Check(handle == 7, "with the handle from the sdk"); }
void serviceClose(Service*) { g_Sdk.Handles--; }
Result kaihenAttachProcess(Service*) { return 0; }
static int g_SdCardOpens;
bool Overlay_OpenSdCard() { g_SdCardOpens++; return true; }
static int g_LogFiles;
void LogFile_Start() { g_LogFiles += g_SdCardOpens; }
static int GetSharedFontLoadState(int) { return g_Sdk.IsLoaded; }
static const void* GetSharedFontAddress(int) { return g_Sdk.OpenError == 0 ? GetFont().FontData : nullptr; }
static size_t GetSharedFontSize(int) { return GetFont().FontDataSize; }

u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
void svcSleepThread(s64) { Check(false, "nothing else uses the mouse"); }
void Stack_Call(void (*function)(), void*) { function(); }

// ---- the game's module, as the console's loader leaves it

enum { Import_Bootstrap = 1, Import_Npad, Import_Unrelated, Import_Missing, Import_Own, Import_Late, Import_OperationMode, Import_HdrStatus,
       Import_TouchStart, Import_TouchState, Import_TouchStates, Import_Gestures,
       Import_MouseStart, Import_MouseStop, Import_MouseStates, Import_RawMouseStates, Import_Count };
static const char* const ImportNames[Import_Count] =
{
    "", "nvnBootstrapLoader", "_ZN2nn3hid13GetNpadStatesEPNS0_16NpadFullKeyStateEiRKj", "_ZN2nn2os10SleepThreadENS_8TimeSpanE",
    "_ZN2nn3hid12GetNpadStateEPNS0_17NpadHandheldStateERKj", "_ZN2nn3hid6detail13GetNpadStatesEPiPNS0_16NpadFullKeyStateEiRKj",
    "_ZN2nn3hid13GetNpadStatesEPNS0_16NpadJoyDualStateEiRKj", "_ZN2nn2oe16GetOperationModeEv",
    "_ZN2nn2vi21QueryDisplayHdrStatusEPbPNS0_15HdrOutputFormatEPtPKNS0_7DisplayE",
    "_ZN2nn3hid21InitializeTouchScreenEii", "_ZN2nn3hid19GetTouchScreenStateILm1EEEvPNS0_16TouchScreenStateIXT_EEE",
    "_ZN2nn3hid20GetTouchScreenStatesILm2EEEiPNS0_16TouchScreenStateIXT_EEEi", "_ZN2nn3hid16GetGestureStatesEPNS0_12GestureStateEi",
    "_ZN2nn3hid16InitializeNmouseEPvmii", "_ZN2nn3hid14FinalizeNmouseEv", "_ZN2nn3hid15GetNmouseStatesEPiPNS0_11NmouseStateEiNS0_12NmouseHandleE",
    "_ZN2nn3hid13GetJcmsStatesEPNS0_9JcmsStateEiRKNS0_10JcmsHandleE",
};

// a module with functions for others. old and new sdks have different tables to find them with
struct Library
{
    alignas(0x1000) struct
    {
        u32 Start, Header;
    } Code;
    alignas(0x1000) char MoreCode[0x1000];
    alignas(0x1000) struct
    {
        char      NotAHeader[8]; // the same letters in other constants
        char      Magic[4];
        s32       DynamicOffset;
        Elf64_Sym Symbols[14];
        char      Names[1024];
        u32       Hash[16];
        // to its own function, and locked before the mod runs, as the sdk does it
        Elf64_Rela LockedLink;
        void*     Locked;
        Elf64_Dyn Dynamic[6];
    } Constants;
};

alignas(0x1000) static struct
{
    alignas(0x1000) struct
    {
        u32 Start, Header;
    } Code;
    alignas(0x1000) struct
    {
        char       Magic[4];
        s32        Dynamic;
        Elf64_Sym  Symbols[Import_Count];
        Elf64_Rela Variables[13], Functions[4];
        char       Names[1536];
    } Constants;
    alignas(0x1000) struct
    {
        Elf64_Dyn Dynamic[8];
        void*     Slots[Import_Count];
        u64       Relative;
    } Data;
    alignas(0x1000) char NotAModule[0x1000];
    Library Empty, OldLibrary, NewLibrary, Sdk;
} g_Module;

static u64 OffsetOf(const void* p) { return (const char*)p - (const char*)&g_Module; }

static void BuildLibrary(Library& library, u64 hash_tag, std::initializer_list<u32> hash, std::initializer_list<std::pair<const char*, void*>> functions)
{
    const auto offset = [&](const void* p) { return (u64)((const char*)p - (const char*)&library); };
    auto& c = library.Constants;
    library.Code.Header = offset(c.Magic);
    memcpy(c.NotAHeader, "MOD0\x10\0\0", 8);
    memcpy(c.Magic, "MOD0", 4);
    c.DynamicOffset = (s32)(offset(c.Dynamic) - offset(c.Magic));
    size_t name = 1;
    Elf64_Sym* symbol = c.Symbols + 1;
    for (const auto& [function_name, function] : functions)
    {
        *symbol++ = { .st_name = (u32)name, .st_shndx = 1, .st_value = offset(function) };
        strcpy(c.Names + name, function_name);
        name += strlen(function_name) + 1;
    }
    std::copy(hash.begin(), hash.end(), c.Hash);
    c.Dynamic[0] = { DT_SYMTAB, { offset(c.Symbols) } };
    c.Dynamic[1] = { DT_STRTAB, { offset(c.Names) } };
    c.Dynamic[2] = { (s64)hash_tag, { offset(c.Hash) } };
    if (functions.size() == 0)
        return;
    c.LockedLink = { offset(&c.Locked), ELF64_R_INFO(2ull, R_AARCH64_JUMP_SLOT), 0 };
    c.Locked = functions.begin()[1].second;
    c.Dynamic[3] = { DT_JMPREL, { offset(&c.LockedLink) } };
    c.Dynamic[4] = { DT_PLTRELSZ, { sizeof(c.LockedLink) } };
}

static void BuildModule()
{
    auto& m = g_Module;
    m.Code.Header = OffsetOf(&m.Constants);
    memcpy(m.Constants.Magic, "MOD0", 4);
    m.Constants.Dynamic = (s32)(OffsetOf(m.Data.Dynamic) - OffsetOf(&m.Constants));
    size_t name = 1;
    for (int i = 1; i < Import_Count; i++)
    {
        m.Constants.Symbols[i].st_name = name;
        strcpy(m.Constants.Names + name, ImportNames[i]);
        name += strlen(ImportNames[i]) + 1;
    }
    const auto link = [&](int import, u64 type) { return Elf64_Rela{ OffsetOf(&m.Data.Slots[import]), ELF64_R_INFO((u64)import, type), 0 }; };
    m.Constants.Variables[0] = { OffsetOf(&m.Data.Relative), ELF64_R_INFO(0, R_AARCH64_RELATIVE), 0x123 };
    m.Constants.Variables[1] = link(Import_Npad, R_AARCH64_GLOB_DAT);
    m.Constants.Variables[2] = link(Import_Missing, R_AARCH64_GLOB_DAT);
    m.Constants.Variables[3] = link(Import_OperationMode, R_AARCH64_GLOB_DAT);
    m.Constants.Variables[4] = link(Import_HdrStatus, R_AARCH64_GLOB_DAT);
    for (int i = 0; i < 8; i++)
        m.Constants.Variables[5 + i] = link(Import_TouchStart + i, R_AARCH64_GLOB_DAT);
    m.Constants.Functions[0] = link(Import_Unrelated, R_AARCH64_JUMP_SLOT);
    m.Constants.Functions[1] = link(Import_Bootstrap, R_AARCH64_JUMP_SLOT);
    m.Constants.Functions[2] = link(Import_Own, R_AARCH64_JUMP_SLOT);
    m.Constants.Functions[3] = link(Import_Late, R_AARCH64_JUMP_SLOT);
    m.Constants.Symbols[Import_Own].st_shndx = 1;
    const Elf64_Dyn dynamic[] =
    {
        { DT_SYMTAB,   { OffsetOf(m.Constants.Symbols) } },
        { DT_STRTAB,   { OffsetOf(m.Constants.Names) } },
        { DT_RELA,     { OffsetOf(m.Constants.Variables) } },
        { DT_RELASZ,   { sizeof(m.Constants.Variables) } },
        { DT_JMPREL,   { OffsetOf(m.Constants.Functions) } },
        { DT_PLTRELSZ, { sizeof(m.Constants.Functions) } },
        { DT_NULL,     { 0 } },
    };
    memcpy(m.Data.Dynamic, dynamic, sizeof(dynamic));
    // these two are only looked up at the first call
    m.Data.Slots[Import_Bootstrap] = m.Data.Slots[Import_Late] = &m.Code;
    m.Data.Slots[Import_Npad] = (void*)GetNpadStates;
    m.Data.Slots[Import_Unrelated] = (void*)Unrelated;
    m.Data.Slots[Import_OperationMode] = (void*)GetOperationMode;
    m.Data.Slots[Import_HdrStatus] = (void*)QueryDisplayHdrStatus;
    m.Data.Slots[Import_TouchStart] = (void*)InitializeTouchScreenRange;
    m.Data.Slots[Import_TouchState] = (void*)GetTouchScreenState<1>;
    m.Data.Slots[Import_TouchStates] = (void*)GetTouchScreenStates<2>;
    m.Data.Slots[Import_Gestures] = (void*)GetGestureStates;
    m.Data.Slots[Import_MouseStart] = (void*)InitializeMouse;
    m.Data.Slots[Import_MouseStop] = (void*)FinalizeMouse;
    m.Data.Slots[Import_MouseStates] = (void*)GetMouseStates;
    m.Data.Slots[Import_RawMouseStates] = (void*)GetRawMouseStates;
    m.Data.Slots[Import_Own] = &m.Code;
    m.Data.Relative = 0x123;
    // nothing for others, so it has no lists at all. the first module of some games is like this
    BuildLibrary(m.Empty, DT_GNU_HASH, { 0, 20, 1, 6, 0, 0 }, {});
    // how many lists there are, the number of symbols, then the lists
    BuildLibrary(m.OldLibrary, DT_HASH, { 1, 3, 1, 0, 2, 0 }, { { ImportNames[Import_Unrelated], (void*)Unrelated }, { ImportNames[Import_Bootstrap], (void*)BootstrapLoader } });
    // nobody can read its code
    m.OldLibrary.Code.Header = 0;
    // one list that starts at symbol 1, a filter of one word, then the hashes of the names, as `readelf` and the linker have them
    BuildLibrary(m.NewLibrary, DT_GNU_HASH, { 1, 1, 1, 0, 0, 0, 1, 0x1274B242, 0x227F067B },
        { { ImportNames[Import_Unrelated], (void*)Unrelated }, { ImportNames[Import_Late], (void*)GetNpadStates } });
    BuildLibrary(m.Sdk, DT_HASH, { 1, 14 },
    {
        { "_ZN2nn2sm10InitializeEv", (void*)SmInitialize }, { "_ZN2nn2sm8FinalizeEv", (void*)SmFinalize },
        { "_ZN2nn2sm16GetServiceHandleEPNS_3svc6HandleEPKcm", (void*)SmGetServiceHandle },
        { "_ZN2nn2pl22GetSharedFontLoadStateENS0_14SharedFontTypeE", (void*)GetSharedFontLoadState },
        { "_ZN2nn2pl20GetSharedFontAddressENS0_14SharedFontTypeE", (void*)GetSharedFontAddress },
        { "_ZN2nn2pl17GetSharedFontSizeENS0_14SharedFontTypeE", (void*)GetSharedFontSize },
        { "_ZN2nn3hid21InitializeTouchScreenEv", (void*)InitializeTouchScreen },
        { "_ZN2nn3hid19GetTouchScreenStateILm16EEEvPNS0_16TouchScreenStateIXT_EEE", (void*)GetTouchScreenState<16> },
        { "_ZN2nn3hid6detail16InitializeNmouseEPvmiiNS0_17NmousePointerTypeE", (void*)TryInitializeMouse },
        { "_ZN2nn3hid6detail14FinalizeNmouseEv", (void*)TryFinalizeMouse },
        { "_ZN2nn3hid16GetNmouseHandlesEPNS0_12NmouseHandleEij", (void*)GetMouseHandles },
        { "_ZN2nn3hid16GetNmouseTypeSetEPNS_4util10BitFlagSetILi32ENS0_10NmouseTypeEEENS0_12NmouseHandleE", (void*)GetMouseTypes },
        { "_ZN2nn3hid14GetNmouseStateEPNS0_11NmouseStateENS0_12NmouseHandleE", (void*)GetMouseState },
    });
}

Result svcQueryMemory(MemoryInfo* out, u32*, u64 address)
{
    const u64 base = (u64)&g_Module;
    const MemoryInfo regions[] =
    {
        { 0, base, 0, 0, Perm_None },
        { (u64)&g_Module.Code, 0x1000, MemType_CodeStatic, 0, Perm_Rx },
        { (u64)&g_Module.Constants, 0x1000, MemType_CodeStatic, 0, Perm_R },
        { (u64)&g_Module.Data, 0x1000, MemType_CodeMutable, 0, Perm_Rw },
        { (u64)g_Module.NotAModule, 0x1000, MemType_CodeStatic, 0, Perm_Rx },
        { (u64)&g_Module.Empty.Code, 0x2000, MemType_CodeStatic, 0, Perm_Rx },
        { (u64)&g_Module.Empty.Constants, 0x1000, MemType_CodeStatic, 0, Perm_R },
        { (u64)&g_Module.OldLibrary.Code, 0x1000, MemType_CodeStatic, 0, Perm_X },
        { (u64)g_Module.OldLibrary.MoreCode, 0x1000, MemType_CodeStatic, 1, Perm_X },
        { (u64)&g_Module.OldLibrary.Constants, 0x1000, MemType_CodeStatic, 0, Perm_R },
        { (u64)&g_Module.NewLibrary.Code, 0x2000, MemType_CodeStatic, 0, Perm_Rx },
        { (u64)&g_Module.NewLibrary.Constants, 0x1000, MemType_CodeStatic, 0, Perm_R },
        { (u64)&g_Module.Sdk.Code, 0x2000, MemType_CodeStatic, 0, Perm_Rx },
        { (u64)&g_Module.Sdk.Constants, 0x1000, MemType_CodeStatic, 0, Perm_R },
        { base + sizeof(g_Module), -(base + sizeof(g_Module)), 0x10, 0, Perm_None },
    };
    for (const MemoryInfo& region : regions)
        if (address - region.addr < region.size)
            *out = region;
    return 0;
}

// ---- the game

static struct
{
    NvnDevice*        Device = (NvnDevice*)0x1000;
    NvnQueue*         Queue = (NvnQueue*)0x2000;
    NvnWindow*        Window = (NvnWindow*)0x3000;
    NvnWindowBuilder* Builder = (NvnWindowBuilder*)0x4000;
    NvnTexture        Textures[3];
    FakeTexture       Pictures[3];
    int               Next;
    u32               Player;        // whose controller it reads
    bool              HasController = true;
    decltype(&DeviceFinalize)           ExitDevice;
    decltype(&WindowBuilderSetDevice)   SetDevice;
    decltype(&WindowBuilderSetTextures) SetTextures;
    decltype(&WindowInitialize)         InitWindow;
    decltype(&QueuePresentTexture)      Present;
} g_Game;

static void QueuePresentTexture(NvnQueue* queue, NvnWindow*, int index)
{
    AddWork(Queue_Game, [index]
    {
        FakeTexture& picture = g_Game.Pictures[index];
        picture.IsShown = true;
        u64 hash = 0;
        if (g_Fake.Shown != nullptr)
        {
            for (const u64 pixel : picture.Pixels)
                hash = (hash ^ pixel) * 0x9E3779B97F4A7C15;
            g_Fake.Shown->push_back(hash);
        }
    });
    QueueFlush(queue);
    g_Fake.Presented++;
    if (!g_Fake.IsSlow)
        RunGpu();
}

static void MakeWindow(int width, int height, int format, NvnRect crop = {})
{
    auto& g = g_Game;
    const NvnTexture* textures[3];
    RunGpu(); // as games do before they give up the old ones
    for (int i = 0; i < 3; i++)
    {
        g.Pictures[i] = { format, width, height, std::vector<u64>((size_t)width * height) };
        Get<FakeTexture>(&g.Textures[i]) = &g.Pictures[i];
        textures[i] = &g.Textures[i];
    }
    g_Fake.Crop = crop;
    g.SetDevice(g.Builder, g.Device);
    g.SetTextures(g.Builder, 3, textures);
    g.InitWindow(g.Window, g.Builder);
}

static void StartGame()
{
    auto& g = g_Game;
    const auto bootstrap = (decltype(&BootstrapLoader))g_Module.Data.Slots[Import_Bootstrap];
    const auto get = (decltype(&DeviceGetProcAddress))bootstrap("nvnDeviceGetProcAddress");
    g.ExitDevice = (decltype(g.ExitDevice))get(g.Device, "nvnDeviceFinalize");
    g.SetDevice = (decltype(g.SetDevice))get(g.Device, "nvnWindowBuilderSetDevice");
    g.SetTextures = (decltype(g.SetTextures))get(g.Device, "nvnWindowBuilderSetTextures");
    g.InitWindow = (decltype(g.InitWindow))get(g.Device, "nvnWindowInitialize");
    g.Present = (decltype(g.Present))get(g.Device, "nvnQueuePresentTexture");
}

// what the game gets
static HidNpadCommonState ReadPad()
{
    HidNpadCommonState states[2];
    const u32 handheld = 0x20;
    const auto read = [&](int import, const u32& id) { ((decltype(&GetNpadStates))g_Module.Data.Slots[import])(states, 2, id); };
    read(Import_Npad, handheld);
    read(Import_Late, g_Game.Player);
    g_Game.HasController &= (states[0].attributes & 1) == (g_Game.Player == 0) && states[0].buttons == states[1].buttons;
    return states[0];
}

// draws and shows a picture, and returns it
static const FakeTexture& PlayFrame()
{
    auto& g = g_Game;
    g_Ns += 16000000;
    ReadPad();
    const int index = g.Next++ % 3;
    AddWork(Queue_Game, [&picture = g.Pictures[index]]
    {
        std::fill(picture.Pixels.begin(), picture.Pixels.end(), Background);
        picture.IsShown = false;
    });
    g.Present(g.Queue, g.Window, index);
    return g.Pictures[index];
}

static const FakeTexture& PlayFrames(int count)
{
    for (int i = 1; i < count; i++)
        PlayFrame();
    return PlayFrame();
}

static void PressSticks()
{
    g_Pad.buttons = BothSticks;
    PlayFrame();
    g_Pad.buttons = 0;
    PlayFrames(2);
}

static u64 At(const FakeTexture& picture, int x, int y) { return picture.Pixels[(size_t)y * picture.Width + x]; }

static bool IsUntouched(const FakeTexture& picture)
{
    for (const u64 pixel : picture.Pixels)
        if (pixel != Background)
            return false;
    return true;
}

// ---- the mod. its window is at 320, 180 in imgui's 1280x720, and 400x200

static bool g_HasSecondWindow, g_HasText, g_OpenText, g_HasLongBox, g_ClosesWithB;
static char g_Text[8];
static ImTextureRef g_Image, g_HudImage;
static ImU32 g_BoxColor;
static int g_Clicks, g_Huds, g_Opens, g_Closes, g_Alpha = 255, g_Boxes, g_LetterSize;

static void DrawMenu()
{
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(200, 100, 50, g_Alpha));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::SetNextWindowPos(ImVec2(320, 180));
    ImGui::SetNextWindowSize(ImVec2(400, 200));
    ImGui::Begin("menu", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize);
    if (ImGui::Button("button"))
        g_Clicks++;
    if (g_ClosesWithB && ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false))
        Overlay_CloseMenu();
    for (int i = 0; i < g_Boxes; i++)
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(330, 190), ImVec2(340, 200), IM_COL32_WHITE);
    if (g_BoxColor != 0)
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(400, 300), ImVec2(500, 350), g_BoxColor);
    // out of the window's lower edge
    if (g_HasLongBox)
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(400, 370), ImVec2(500, 400), IM_COL32_WHITE);
    // at 600, 280, and 100x50. there are letters after it
    if (g_Image.GetTexID() != 0)
    {
        ImGui::SetCursorScreenPos(ImVec2(600, 280));
        ImGui::Image(g_Image, ImVec2(100, 50));
        ImGui::Text("text");
    }
    if (g_LetterSize != 0)
    {
        ImGui::PushFont(nullptr, (float)g_LetterSize);
        ImGui::Text("size %d", g_LetterSize);
        ImGui::PopFont();
    }
    if (g_HasText)
    {
        if (g_OpenText)
            ImGui::SetKeyboardFocusHere();
        ImGui::InputText("text", g_Text, sizeof(g_Text));
    }
    ImGui::End();
    if (g_HasSecondWindow)
    {
        ImGui::SetNextWindowPos(ImVec2(1200, 680));
        ImGui::SetNextWindowSize(ImVec2(400, 200));
        ImGui::Begin("partly off the screen", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoFocusOnAppearing);
        ImGui::End();
    }
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

// at 40, 20, and 100x50
static void DrawHud()
{
    g_Huds++;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(200, 100, 50, 255));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::SetNextWindowPos(ImVec2(40, 20));
    ImGui::SetNextWindowSize(ImVec2(100, 50));
    ImGui::Begin("hud", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs);
    if (g_HudImage.GetTexID() != 0)
        ImGui::GetWindowDrawList()->AddImage(g_HudImage, ImVec2(40, 20), ImVec2(140, 70));
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

// the four corners of the window, and one pixel outside of each
static void CheckWindow(const FakeTexture& picture, NvnRect window, u64 color, const char* name)
{
    const int x0 = window.X, y0 = window.Y, x1 = window.X + window.Width - 1, y1 = window.Y + window.Height - 1;
    const bool is_inside = At(picture, x0, y0) == color && At(picture, x1, y0) == color && At(picture, x0, y1) == color && At(picture, x1, y1) == color;
    const bool is_outside = At(picture, x0 - 1, y0) == Background && At(picture, x1 + 1, y0) == Background && At(picture, x0, y0 - 1) == Background &&
                            At(picture, x0, y1 + 1) == Background && At(picture, x1, y1 + 1) == Background;
    Check(is_inside, (std::string(name) + ": the window is there").c_str());
    Check(is_outside, (std::string(name) + ": nothing next to it changes").c_str());
}

// each picture is different
static std::vector<u64> PlayChanges(bool is_slow)
{
    std::vector<u64> shown;
    g_Fake.Shown = &shown;
    g_Fake.IsSlow = is_slow;
    for (int i = 1; i <= 20; i++)
    {
        g_Alpha = 255 - 5 * i;
        PlayFrame();
    }
    g_Alpha = 255;
    g_Fake.IsSlow = false;
    PlayFrame();
    g_Fake.Shown = nullptr;
    return shown;
}

// in a process of its own, as the mod only looks for them once
static bool ShowsMenuWithoutFonts(void (*change)(), const char* log)
{
    const pid_t child = fork();
    if (child == 0)
    {
        change();
        PressSticks();
        const bool has_menu = At(PlayFrame(), 1000, 550) == WindowColor && ImGui::GetIO().Fonts->Fonts[0]->Sources.Size == 1;
        _exit(has_menu && strstr(Mod_GetLog(), log) != nullptr && g_Sdk.Users == 0 && g_Sdk.Handles == 0 ? 0 : 1);
    }
    int status = 1;
    waitpid(child, &status, 0);
    return status == 0;
}

static void TestFonts()
{
    Check(ShowsMenuWithoutFonts([] { g_Sdk.OpenError = 0x1234; }, "0x1234"), "keeps imgui's font if the game can't open the system fonts");
    Check(ShowsMenuWithoutFonts([] { g_Module.Sdk.Constants.Names[1] = 0; }, "no nn::sm"), "or if its sdk doesn't have them");
    const auto get_source = [](ImWchar letter) { return ImGui::GetIO().Fonts->Fonts[0]->GetFontBaked(20)->FindGlyph(letter)->SourceIdx; };
    PressSticks();
    Check(ImGui::GetIO().Fonts->Fonts[0]->Sources.Size == 1 && get_source(u'Ó') == 0, "opens before the system fonts are loaded");
    g_Sdk.IsLoaded = true;
    PlayFrames(3);
    Check(ImGui::GetIO().Fonts->Fonts[0]->Sources.Size == 8, "adds them once they are");
    Check(get_source(u'Ó') == 1 && get_source('O') == 0, "and uses their letters");
    Check(g_Sdk.Users == 0 && g_Sdk.Handles == 0 && Mod_GetLog()[0] == 0, "without leaving anything open");
    PressSticks();
}

static void SetHdr(bool is_hdr)
{
    g_IsHdr = is_hdr;
    bool on;
    u32 format;
    u16 nits;
    ((decltype(&QueryDisplayHdrStatus))g_Module.Data.Slots[Import_HdrStatus])(&on, &format, &nits, nullptr);
}

// a texture with the color of the window has to look like the window, whatever the game's picture is like
static void CheckImage(int format, const char* name)
{
    MakeWindow(1280, 720, format);
    const FakeTexture& picture = PlayFrames(3);
    const FakeLayout layout = GetLayout(format == NvnFormat_RGBA8_SRGB ? NvnFormat_RGBA8 : format);
    const u64 window = At(picture, 500, 300), image = At(picture, 650, 305);
    bool is_same = window != Background;
    for (int i = 0; i < 4; i++)
    {
        const u64 max = (1ull << layout.Bits[i]) - 1;
        is_same &= std::abs((s64)(window >> layout.At[i] & max) - (s64)(image >> layout.At[i] & max)) <= 1;
    }
    Check(is_same, name);
}

// see-through colors have to look like the ones that imgui would get without hdr
static bool IsBlendedLikeSrgb(int format, ImU32 color, ImU32 opaque)
{
    MakeWindow(1280, 720, format);
    const FakeLayout layout = GetLayout(format);
    g_BoxColor = color;
    const u64 blended = At(PlayFrames(2), 450, 325);
    g_BoxColor = opaque;
    const u64 expected = At(PlayFrames(2), 450, 325);
    g_BoxColor = 0;
    bool is_same = true;
    for (int i = 0; i < 3; i++)
    {
        const u64 max = (1ull << layout.Bits[i]) - 1;
        const s64 difference = (s64)(blended >> layout.At[i] & max) - (s64)(expected >> layout.At[i] & max);
        // the expected color is rounded to 8 bits. half floats have more steps for that
        is_same &= std::abs(difference) <= (layout.Bits[i] == 16 ? 24 : 3);
    }
    return is_same;
}

static void TestBlending()
{
    PressSticks();
    // the window that it expects is the one of the style
    const ImVec4 style_color = std::exchange(ImGui::GetStyle().Colors[ImGuiCol_WindowBg], ImVec4(200 / 255.0f, 100 / 255.0f, 50 / 255.0f, 1));
    for (const bool is_hdr : { false, true })
    {
        SetHdr(is_hdr);
        for (const int format : { NvnFormat_RGB10A2, NvnFormat_RGBA16F })
        {
            // 40% of 66, 150, 250, and half of black, white and the window's own color
            const bool is_right = IsBlendedLikeSrgb(format, IM_COL32(66, 150, 250, 102), IM_COL32(146, 120, 130, 255)) &&
                                  IsBlendedLikeSrgb(format, IM_COL32(0, 0, 0, 128), IM_COL32(100, 50, 25, 255)) &&
                                  IsBlendedLikeSrgb(format, IM_COL32(255, 255, 255, 128), IM_COL32(228, 178, 153, 255)) &&
                                  IsBlendedLikeSrgb(format, IM_COL32(200, 100, 50, 128), IM_COL32(200, 100, 50, 255));
            Check(is_right, (std::string("see-through colors are right in ") + (format == NvnFormat_RGB10A2 ? "10 bits" : "half floats") + (is_hdr ? " with hdr" : "")).c_str());
        }
    }
    SetHdr(false);
    ImGui::GetStyle().Colors[ImGuiCol_WindowBg] = style_color;
    MakeWindow(1920, 1080, NvnFormat_RGBA8);
    PressSticks();
}

static void TestImages()
{
    // the texture has no alpha, as some of the games' have
    FakeTexture fake = { NvnFormat_RGBA8_SRGB, 2, 2, std::vector<u64>(4, WindowColor & 0xFFFFFF) };
    NvnTexture texture;
    Get<FakeTexture>(&texture) = &fake;
    MakeWindow(1280, 720, NvnFormat_RGBA8);
    PressSticks();
    const std::vector<u64> without = PlayFrame().Pixels;
    g_Image = &texture;
    CheckWindow(PlayFrames(2), { 320, 180, 400, 200 }, WindowColor, "a window with an image");
    fake.Pixels.assign(4, 0x80FFFFFF);
    const u64 half = At(PlayFrames(2), 650, 305);
    // half of white, and half of the window's 200, 100, 50
    Check(half == 0xFF99B2E4, "blends an image with its alpha");
    g_Image = Mod_WithoutAlpha(&texture);
    Check(At(PlayFrames(2), 650, 305) == 0xFFFFFFFF && At(PlayFrame(), 600, 280) == 0xFFFFFFFF && At(PlayFrame(), 699, 329) == 0xFFFFFFFF &&
          At(PlayFrame(), 599, 280) == WindowColor && At(PlayFrame(), 650, 330) != 0xFFFFFFFF, "or ignores it");

    fake.Pixels.assign(4, WindowColor & 0xFFFFFF);
    CheckImage(NvnFormat_RGBA8, "an image has the right colors");
    CheckImage(NvnFormat_RGBA8_SRGB, "in an srgb picture too");
    CheckImage(NvnFormat_RGBA16F, "or a linear one");
    MakeWindow(1280, 720, 0x7FFF);
    PlayFrame();
    MakeWindow(1280, 720, NvnFormat_RGBA16F);
    PressSticks();
    CheckImage(NvnFormat_RGBA16F, "also after a picture that isn't supported");
    SetHdr(true);
    CheckImage(NvnFormat_RGB10A2, "or hdr10");
    // 200, 100, 50 at 203 nits, with hdr10's primaries
    const u64 hdr = At(PlayFrame(), 500, 300);
    const auto is_near = [&](int shift, int expected) { return std::abs((int)(hdr >> shift & 0x3FF) - expected) <= 1; };
    Check(is_near(0, 500) && is_near(10, 408) && is_near(20, 307), "colors are as strong in hdr10 as without it, and dark ones as bright");
    CheckImage(NvnFormat_RGBA16F, "or linear hdr");
    SetHdr(false);
    MakeWindow(1280, 720, NvnFormat_RGBA8);

    // 0.22 of linear light is 0.5 in srgb
    fake = { NvnFormat_R11G11B10F, 1, 1, { 0x383838 } };
    g_Image = Mod_WithoutAlpha(&texture);
    const u64 linear = At(PlayFrames(2), 650, 305) & 0xFF;
    Check(linear >= 127 && linear <= 129, "shows linear textures as bright as they are");
    fake = { NvnFormat_RGBA8_SRGB, 2, 2, std::vector<u64>(4) };

    fake.Target = NvnTextureTarget_Cubemap;
    fake.Pixels.assign(4, 0xFFFFFF);
    Check(At(PlayFrames(2), 650, 305) == 0xFFFFFFFF, "shows a side of a cubemap");
    fake.Target = 2;
    Check(PlayFrames(2).Pixels != without && At(PlayFrame(), 650, 305) == WindowColor && strstr(Mod_GetLog(), "2d") != nullptr,
          "says that it can't show a 3d texture, and draws the rest");
    fake.Target = NvnTextureTarget_2D;

    // the gpu is behind, and still has to get the texture of each picture
    FakeTexture others[8];
    NvnTexture objects[8];
    g_Fake.IsSlow = true;
    std::vector<u64> shown;
    g_Fake.Shown = &shown;
    for (int i = 0; i < 8; i++)
    {
        others[i] = { NvnFormat_RGBA8, 1, 1, { 0xFF000000u | i * 30 } };
        Get<FakeTexture>(&objects[i]) = &others[i];
        g_Image = &objects[i];
        PlayFrame();
        objects[i] = {}; // as if the game deleted it right after
    }
    RunGpu();
    g_Fake.Shown = nullptr;
    g_Fake.IsSlow = false;
    Check(std::set(shown.end() - 8, shown.end()).size() == 8, "a slow gpu still shows each image");
    g_Image = {};
    Check(PlayFrames(2).Pixels == without, "and nothing is left of them");
    PressSticks();

    // the menu is closed. what shows a texture is drawn again for each picture, as the game can delete it
    Overlay_SetHudShown(true);
    PlayFrames(2);
    g_Huds = 0;
    g_HudImage = Mod_WithoutAlpha(&texture);
    PlayFrames(40);
    g_Huds = 0;
    Check(At(PlayFrames(10), 90, 45) == 0xFFFFFFFF && g_Huds == 10, "draws a hud with an image for each picture");
    g_HudImage = {};
    PlayFrame();
    g_Huds = 0;
    PlayFrames(10);
    Check(g_Huds <= 1, "but not without one");
    Overlay_SetHudShown(false);
    MakeWindow(1920, 1080, NvnFormat_RGBA8);
    PlayFrame();
}

// the font works, and the first image doesn't. in a process of its own, as the mod doesn't try again
static void TestBrokenImages()
{
    fflush(stdout);
    const pid_t child = fork();
    if (child != 0)
    {
        int status = 1;
        waitpid(child, &status, 0);
        return Check(status == 0, "all of these passed");
    }
    FakeTexture fake = { NvnFormat_RGBA8, 1, 1, { 0 } };
    NvnTexture texture;
    Get<FakeTexture>(&texture) = &fake;
    PressSticks();
    Check(!IsUntouched(PlayFrame()), "shows the menu without an image");
    g_Fake.IsBroken = true;
    Check(!IsUntouched(PlayFrame()), "and doesn't look for errors anymore");
    g_Image = &texture;
    PlayFrame();
    Check(IsUntouched(PlayFrame()) && strstr(Mod_GetLog(), "can't draw") != nullptr, "says that the gpu can't draw images");
    fflush(stdout);
    _exit(g_Failures != 0);
}

static void TestHud()
{
    const NvnRect hud = { 60, 30, 150, 75 };
    Overlay_SetHudShown(true);
    g_Pad.buttons = HidNpadButton_A;
    CheckWindow(PlayFrame(), hud, WindowColor, "hud");
    Check(ReadPad().buttons == HidNpadButton_A, "the game keeps its input with a hud");
    g_Pad.buttons = 0;
    g_Huds = 0;
    PlayFrames(100); // 1.6 seconds
    Check(g_Huds == 3, "the hud is only drawn as often as it should be");
    CheckWindow(PlayFrame(), hud, WindowColor, "hud in between");
    g_Fake.IsSlow = true;
    PlayFrames(12);
    g_Fake.IsSlow = false;
    CheckWindow(PlayFrame(), hud, WindowColor, "hud after the gpu was slow");
    // linear half floats
    MakeWindow(1920, 1080, NvnFormat_RGBA16F);
    CheckWindow(PlayFrame(), hud, 0x3C0028153014389F, "hud after the game made new pictures");
    MakeWindow(1280, 720, NvnFormat_RGBA16F);
    CheckWindow(PlayFrame(), { 40, 20, 100, 50 }, 0x3C0028153014389F, "or smaller ones");
    MakeWindow(1920, 1080, NvnFormat_RGBA8);

    PressSticks();
    CheckWindow(PlayFrame(), hud, WindowColor, "hud next to the menu");
    CheckWindow(PlayFrame(), { 480, 270, 600, 300 }, WindowColor, "menu next to the hud");

    MakeWindow(1920, 1080, 0x7FFF);
    PlayFrames(2);
    MakeWindow(1920, 1080, NvnFormat_RGBA8);
    g_Opens = 0;
    PressSticks();
    Check(g_Opens == 1, "the menu opens again after a picture that isn't supported");
    PressSticks();
    Overlay_SetHudShown(false);
    Check(IsUntouched(PlayFrame()), "the hud can be turned off");
}

// a mod keeps the game in its present. returns how many pictures the game could make
static int PauseGame(int ms)
{
    int pictures = 0;
    for (const u64 end = g_Ns + ms * 1000000ull; g_Ns < end; g_Ns += 16000000)
        if (Mod_NeedsPicture())
        {
            PlayFrame();
            pictures++;
        }
    return pictures;
}

static void TestPause()
{
    PlayFrames(3);
    Check(PauseGame(10000) == 0, "a paused game makes no pictures");
    g_Pad.buttons = HidNpadButton_A;
    Check(PauseGame(1000) == 0, "also not for buttons without the menu");
    g_Pad.buttons = BothSticks;
    PauseGame(50);
    g_Pad.buttons = 0;
    PauseGame(500);
    CheckWindow(PlayFrame(), { 480, 270, 600, 300 }, WindowColor, "the menu opens while the game doesn't read the controllers");
    PlayFrames(3);
    Check(PauseGame(10000) == 0, "and needs no pictures while nothing changes");
    g_Pad.buttons = HidNpadButton_Down;
    Check(PauseGame(100) == 3, "a button needs a few");
    const int held = PauseGame(1000);
    Check(held >= 5 && held <= 10, "and some more while it's held");
    g_Pad.buttons = 0;
    PauseGame(100);
    const bool had_controller = g_Game.HasController;
    g_Pad.attributes = 0;
    const int searched = PauseGame(10000);
    Check(searched >= 8 && searched <= 20, "the game can look for another controller");
    g_Pad.attributes = HidNpadAttribute_IsConnected;
    PlayFrames(3);
    g_Game.HasController = had_controller;
    PressSticks();
    Check(IsUntouched(PlayFrame()), "and the menu closes again");
}

// what the game gets
static bool HasTouch()
{
    TouchStates<1> state;
    TouchStates<2> states[3];
    HidGestureState gestures[2];
    const auto& slots = g_Module.Data.Slots;
    ((decltype(&GetTouchScreenState<1>))slots[Import_TouchState])(&state);
    const int count = ((decltype(&GetTouchScreenStates<2>))slots[Import_TouchStates])(states, 3);
    ((decltype(&GetGestureStates))slots[Import_Gestures])(gestures, 2);
    const bool has_touch = state.Count == 1;
    Check(count == 3 && std::ranges::all_of(states, [&](const auto& s) { return s.Count == has_touch; }) &&
          std::ranges::all_of(gestures, [&](const auto& g) { return (g.type == HidGestureType_Tap) == has_touch && g.point_count == has_touch; }), "touches and gestures of the game are the same");
    return has_touch;
}

static void Tap(int x, int y)
{
    g_Touch.IsDown = true;
    g_Touch.X = x;
    g_Touch.Y = y;
    PlayFrames(2);
    g_Touch.IsDown = false;
    PlayFrames(2);
}

static void TestTouch()
{
    // where the button is
    static constexpr int x = 350, y = 200;
    g_Clicks = 0;
    PressSticks();
    Check(g_Touch.Starts == 1 && g_Touch.Width == 1920, "turned the touch screen on once, as the game doesn't use it yet");
    Tap(x, y);
    Check(g_Clicks == 1, "a finger presses buttons in the menu");
    Tap(x, y + 300);
    Check(g_Clicks == 1, "but not from somewhere else");

    ((decltype(&InitializeTouchScreenRange))g_Module.Data.Slots[Import_TouchStart])(1280, 720);
    Check(g_Touch.Starts == 2 && g_Touch.Width == 1280, "the game can choose another range");
    Tap(x, y);
    Check(g_Clicks == 2, "and the finger is still in the right place");

    PlayFrames(3);
    g_Touch.IsDown = true;
    Check(PauseGame(100) == 3, "a paused game makes a few pictures for a touch");
    g_Touch.IsDown = false;
    PauseGame(100);
    PlayFrames(3);
    Check(g_Clicks == 3, "and it presses a button too");

    g_Touch.IsDown = true;
    PlayFrame();
    Check(!HasTouch(), "the game gets no touches while the menu is open");
    PressSticks();
    Check(IsUntouched(PlayFrame()) && !HasTouch(), "also not the one from before the menu closed");
    g_Touch.IsDown = false;
    PlayFrames(2);
    g_Touch.IsDown = true;
    PlayFrame();
    Check(HasTouch() && g_Touch.Starts == 2, "but the next one");

    PressSticks();
    Check(!IsUntouched(PlayFrame()) && g_Clicks == 3, "a finger that was there before the menu opened presses nothing");
    g_Touch.IsDown = false;
    PlayFrames(3);
    Check(g_Clicks == 3, "also not once it's gone");
    PressSticks();
}

// what the game gets. its states are all the same
static MouseState ReadMouse()
{
    MouseState states[2];
    int count = 0;
    ((decltype(&GetMouseStates))g_Module.Data.Slots[Import_MouseStates])(&count, states, 2, MouseHandle);
    Check(count == 2 && memcmp(&states[0], &states[1], sizeof(states[0])) == 0, "the game gets all states of the mouse");
    return states[0];
}

static int ReadRawMouse() { return ((decltype(&GetRawMouseStates))g_Module.Data.Slots[Import_RawMouseStates])(nullptr, 3, nullptr); }

static bool IsPointing() { return ImGui::GetIO().MouseDrawCursor; }

static void MoveMouse(int x, int y)
{
    g_Mouse.X = x;
    g_Mouse.Y = y;
    PlayFrames(2);
}

static void Click(u64 button = HidNpadButton_ZR)
{
    g_Pad.buttons = button;
    PlayFrames(2);
    g_Pad.buttons = 0;
    PlayFrames(2);
}

static void TestMouse()
{
    static constexpr int x = 350, y = 200;
    alignas(0x1000) static char memory[0xC000];
    const auto start = (decltype(&InitializeMouse))g_Module.Data.Slots[Import_MouseStart];
    const auto stop = (decltype(&FinalizeMouse))g_Module.Data.Slots[Import_MouseStop];
    g_Clicks = 0;
    Check(g_Mouse.Starts == 1 && g_Mouse.Memory != nullptr, "turned the mouse on once, as the game doesn't use it yet");
    g_Mouse.IsConnected = g_Mouse.IsOnSurface = true;
    PressSticks();
    Check(!IsPointing(), "there's no pointer until the joy-con moves");
    MoveMouse(x, y);
    Check(IsPointing() && ImGui::GetIO().MousePos.x == x && ImGui::GetIO().MousePos.y == y, "then there is one");
    Click();
    Check(g_Clicks == 1 && IsPointing() && !ImGui::IsKeyDown(ImGuiKey_GamepadR2), "zr clicks, and is nothing else");
    Click(HidNpadButton_ZL);
    Check(g_Clicks == 1 && !IsPointing(), "the rest of the controller hides it");
    MoveMouse(x + 100, y);
    Check(IsPointing(), "until it moves again");
    PlayFrames(200);
    Check(!IsPointing(), "doing nothing hides it too");

    start(memory, sizeof(memory), 1280, 720);
    Check(g_Mouse.Starts == 2 && g_Mouse.Stops == 1 && g_Mouse.Memory == memory, "the game can turn it on itself, with another range");
    MoveMouse(x, y);
    Click();
    Check(g_Clicks == 2, "and the pointer is still in the right place");

    PlayFrames(3);
    g_Mouse.X = x + 5;
    Check(PauseGame(100) == 3, "a paused game makes a few pictures when it moves");
    stop();
    PlayFrames(2);
    Check(g_Mouse.Starts == 3 && g_Mouse.Memory != memory, "if the game turns it off, the menu turns it on again");
    start(memory, sizeof(memory), 1920, 1080);

    PressSticks();
    g_Mouse.Wheel = 120;
    MoveMouse(640, 360);
    MouseState state = ReadMouse();
    Check(IsUntouched(PlayFrame()) && state.X == 960 && state.Y == 540 && state.WheelX == 120 && state.WheelY == 120 && state.Buttons == 1 && state.Flags == 3 && ReadRawMouse() == 3,
          "without the menu, the game gets the mouse");
    PressSticks();
    MoveMouse(x, y);
    state = ReadMouse();
    Check(state.X == 960 && state.Y == 540 && state.WheelX == 0 && state.WheelY == 0 && state.Buttons == 0 && state.Flags == 1 && ReadRawMouse() == 0,
          "with it, nothing moves there");
    PressSticks();
    MoveMouse(x, y);
    Check(ReadMouse().X == x * 3 / 2 && ReadMouse().Flags == 3, "and then it's back");
    g_Mouse.IsConnected = false;
}

static void TestMenuButtons()
{
    g_Overlay.Info.MenuButtons = HidNpadButton_L | HidNpadButton_Down;
    PressSticks();
    Check(IsUntouched(PlayFrame()), "both sticks don't open a menu with its own buttons");
    g_Pad.buttons = HidNpadButton_L;
    Check(IsUntouched(PlayFrames(2)) && ReadPad().buttons == HidNpadButton_L, "one of them isn't enough, and the game gets it");
    g_Pad.buttons = 0;
    PlayFrames(3);
    // paused, as that looks for the buttons too
    g_Pad.buttons = HidNpadButton_L | HidNpadButton_Down;
    PauseGame(50);
    Check(!IsUntouched(PlayFrame()) && ReadPad().buttons == 0, "all of them open it");
    g_Pad.buttons = 0;
    PlayFrames(3);
    g_Pad.buttons = HidNpadButton_L | HidNpadButton_Down;
    Check(IsUntouched(PlayFrame()) && ReadPad().buttons == 0, "and close it");
    g_Pad.buttons = 0;
    PlayFrame();
    g_Overlay.Info.MenuButtons = 0;
}

static void TestCloseMenu()
{
    g_ClosesWithB = true;
    Overlay_CloseMenu();
    PressSticks();
    Check(!IsUntouched(PlayFrame()), "closing the menu before it's open does nothing");
    const int closes = g_Closes;
    PlayFrames(2);
    const bool stays = g_Closes == closes;
    g_Pad.buttons = HidNpadButton_B;
    PlayFrame();
    const bool is_gone = IsUntouched(PlayFrame());
    Check(is_gone && ReadPad().buttons == 0, "the mod can close it with b, and the game doesn't get that");
    PlayFrames(2);
    Check(stays && g_Closes == closes + 1, "it's told once that it's closed");
    g_Pad.buttons = 0;
    PlayFrame();
    g_Pad.buttons = HidNpadButton_B;
    PlayFrame();
    Check(ReadPad().buttons == HidNpadButton_B, "but the next one");
    g_Pad.buttons = 0;
    PlayFrame();
    g_ClosesWithB = false;

    PressSticks();
    PlayFrames(3);
    Overlay_GoBack();
    PlayFrame();
    Check(IsUntouched(PlayFrame()), "going back closes it too, there is no list");

    PressSticks();
    PlayFrames(3);
    const bool is_paused = PauseGame(1000) == 0;
    Overlay_CloseMenu();
    Check(is_paused && PauseGame(1000) == 2 && IsUntouched(g_Game.Pictures[(g_Game.Next - 1) % 3]), "it also goes away while the game is paused");
}

int main()
{
    BuildModule();
    Overlay_SetHudShown(false);
    const char* name = Links_FindName("16GetOperationMode");
    Check(name != nullptr && strcmp(name, ImportNames[Import_OperationMode]) == 0 && Links_FindName("NoSuchFunction") == nullptr, "finds the full name of a function from a part of it");
    Check(Links_Find(ImportNames[Import_Bootstrap]) == (void*)BootstrapLoader, "finds a function in a module whose code can't be read");
    Check(R_SUCCEEDED(Overlay_Run({ .Name = "test", .OnDrawMenu = DrawMenu, .OnDrawHud = DrawHud, .OnOpenMenu = [] { g_Opens++; }, .OnCloseMenu = [] { g_Closes++; } })) && Mod_GetLog()[0] == 0, "finds the game's links");
    Check(g_SdCardOpens == 1 && g_LogFiles == 1, "opens the sd card before the game starts, then writes the log there");
    Check(g_Module.Data.Slots[Import_Unrelated] == (void*)Unrelated && g_Module.Data.Slots[Import_Missing] == nullptr && g_Module.Data.Relative == 0x123,
          "leaves other links alone");
    Check(g_Module.Data.Slots[Import_Own] == &g_Module.Code, "and those of the module that reads the controllers");
    Check(g_Module.OldLibrary.Constants.Locked == (void*)BootstrapLoader, "and those that can't be changed");

    StartGame();
    MakeWindow(1920, 1080, NvnFormat_RGBA8);
    TestFonts();
    g_Fake.Presented = 0;
    g_Pad.buttons = HidNpadButton_A;
    g_Pad.analog_stick_l = { 1000, -2000 };
    Check(IsUntouched(PlayFrames(3)), "shows nothing until the menu opens");
    Check(ReadPad().buttons == HidNpadButton_A && ReadPad().analog_stick_l.y == -2000, "the game gets its input");
    Check(g_Fake.Presented == 3, "the game's pictures are still shown");

    g_Pad.buttons = BothSticks;
    PlayFrame();
    Check(ReadPad().buttons == 0 && ReadPad().analog_stick_l.x == 0, "the game gets no input once the menu is open");
    g_Pad.buttons = 0;
    g_Pad.analog_stick_l = {};
    CheckWindow(PlayFrames(3), { 480, 270, 600, 300 }, WindowColor, "1080p");
    const OverlayStatus& status = Overlay_GetStatus();
    const auto call_mode = (int (*)())g_Module.Data.Slots[Import_OperationMode];
    Check(call_mode() == 0, "the game learns that it's handheld");
    PlayFrames(100);
    Check(status.Handheld && status.Width == 1920 && status.Height == 1080 && status.Redraws > 60 && status.Redraws < 65, "and the mod too");
    g_OperationMode = 1;
    call_mode();
    PlayFrame();
    Check(!status.Handheld, "or that it's docked");

    const int uploads = g_Fake.Uploads;
    PlayFrames(3);
    Check(g_Fake.Uploads == uploads, "uploads nothing while nothing changes");

    g_Pad.buttons = HidNpadButton_A;
    PlayFrames(2);
    g_Pad.buttons = 0;
    PlayFrames(2);
    Check(g_Clicks == 1, "the controller presses buttons in the menu");

    g_HasText = g_OpenText = true;
    PlayFrame();
    g_OpenText = false;
    const FakeTexture& keyboard = PlayFrames(4);
    // on its space key, and one pixel left and right of it all
    Check(At(keyboard, 600, 990) != Background && At(keyboard, 182, 700) == Background && At(keyboard, 1737, 700) == Background, "shows the keyboard for a text field");
    for (const u64 button : { HidNpadButton_Y, HidNpadButton_Plus })
    {
        g_Pad.buttons = button;
        PlayFrames(2);
        g_Pad.buttons = 0;
        PlayFrames(2);
    }
    Check(strcmp(g_Text, " ") == 0, "and types with it");
    g_HasText = false;
    PlayFrames(3);
    const std::vector<u64> one_window = PlayFrame().Pixels;
    g_HasSecondWindow = true;
    const FakeTexture& two_windows = PlayFrames(3);
    Check(At(two_windows, 1919, 1079) == WindowColor && At(two_windows, 1799, 1079) == Background, "cuts off windows at the edge of the screen");

    g_Fake.IsSlow = true;
    for (int i = 0; i < 12; i++)
    {
        // each of these changes another part of the picture
        g_HasSecondWindow = i % 2 == 0;
        g_Pad.buttons = i == 5 ? HidNpadButton_A : 0;
        PlayFrame();
    }
    g_HasSecondWindow = false;
    g_Fake.IsSlow = false;
    Check(PlayFrames(3).Pixels == one_window, "a slow gpu still gets all changes");
    Check(g_Clicks == 2, "and no press gets lost");
    const std::vector<u64> shown = PlayChanges(false);
    Check(std::set(shown.begin(), shown.end()).size() == 21 && PlayChanges(true) == shown, "a slow gpu shows the same pictures");
    g_Boxes = 3700; // 0.9 MB, so the gpu has to be done with some of the last four
    Check(PlayChanges(false) == PlayChanges(true), "and those that need much memory");
    g_Boxes = 10700; // 2.6 MB
    PlayFrame();
    Check(Mod_GetLog()[0] == 0, "one alone can have most of the memory");
    g_Boxes = 0;
    g_Fake.IsSlow = true;
    for (g_LetterSize = 20; g_LetterSize < 180; g_LetterSize += 8)
        PlayFrame();
    g_LetterSize = 0;
    g_Fake.IsSlow = false;
    Check(PlayFrames(2).Pixels == one_window, "and can go on with new textures for the font");

    // half of the game's 96, 64, 32 and half of the window's 200, 100, 50. the game's alpha stays as it is
    g_Alpha = 128;
    CheckWindow(PlayFrames(2), { 480, 270, 600, 300 }, 0xFF295294, "a see-through window");
    g_Alpha = 255;
    Check(g_Fake.BlurredLetters == 0, "letters are on whole pixels");

    g_Boxes = 20000;
    Check(IsUntouched(PlayFrame()) && strstr(Mod_GetLog(), "too much") != nullptr, "says that there is too much to draw");
    g_Boxes = 0;
    Check(PlayFrames(2).Pixels == one_window, "and goes on once there is less");

    // the game shows less of its picture to be faster, while the gpu is still drawing
    g_Fake.IsSlow = true;
    g_HasSecondWindow = true;
    PlayFrame();
    g_Fake.Crop = { 0, 0, 1280, 720 };
    PlayFrames(8);
    g_HasSecondWindow = false;
    g_Fake.IsSlow = false;
    CheckWindow(PlayFrames(3), { 320, 180, 400, 200 }, WindowColor, "1080p to 720p");

    // the game makes new pictures when the console is docked
    MakeWindow(2560, 1440, NvnFormat_BGRA8);
    CheckWindow(PlayFrames(3), { 640, 360, 800, 400 }, 0xFFC86432, "1440p, bgr");
    MakeWindow(3840, 2160, NvnFormat_RGB10A2);
    // 200, 100 and 50 of 255
    CheckWindow(PlayFrames(3), { 960, 540, 1200, 600 }, 3u << 30 | 201u << 20 | 401u << 10 | 802u, "2160p, 10 bits");
    MakeWindow(1920, 1080, NvnFormat_RGBA8_SRGB, { 0, 0, 1280, 720 });
    CheckWindow(PlayFrames(3), { 320, 180, 400, 200 }, WindowColor, "720p in a larger picture");
    MakeWindow(1920, 1080, NvnFormat_RGBA16F);
    Check(At(PlayFrames(3), 500, 300) >> 48 == 0x3C00, "writes half floats");
    g_Fake.Origin = 0;
    MakeWindow(1920, 1080, NvnFormat_RGBA8);
    g_HasLongBox = true;
    const FakeTexture& flipped = PlayFrames(3);
    CheckWindow(flipped, { 480, 1080 - 270 - 300, 600, 300 }, WindowColor, "upside down");
    Check(At(flipped, 700, 1080 - 570 + 5) == 0xFFFFFFFF && At(flipped, 700, 1080 - 570 - 1) == Background, "and cuts off what isn't in the window");
    g_HasLongBox = false;
    g_Fake.IsSlow = true;
    g_HasSecondWindow = true;
    PlayFrame();
    g_Fake.Crop = { 0, 360, 1280, 720 };
    PlayFrames(8);
    g_HasSecondWindow = false;
    g_Fake.IsSlow = false;
    CheckWindow(PlayFrames(3), { 320, 1080 - 180 - 200, 400, 200 }, WindowColor, "upside down, 1080p to 720p");
    g_Fake.Origin = 1;

    // after a video
    g_Game.Device = (NvnDevice*)0x5000;
    g_Fake.QueueSize = 0x123456; // our drawings get less then
    MakeWindow(1920, 1080, NvnFormat_RGBA8);
    CheckWindow(PlayFrames(3), { 480, 270, 600, 300 }, WindowColor, "another device");
    g_Game.ExitDevice(g_Game.Device);
    Check(g_Fake.Objects == 0, "gives everything back before the game ends nvn");
    MakeWindow(1920, 1080, NvnFormat_RGBA8);
    CheckWindow(PlayFrames(3), { 480, 270, 600, 300 }, WindowColor, "the same device again");

    // closing it with the sticks doesn't press them in the game
    MakeWindow(1920, 1080, NvnFormat_RGBA8);
    PlayFrame();
    g_Pad.buttons = BothSticks;
    Check(IsUntouched(PlayFrame()), "the menu closes");
    Check(ReadPad().buttons == 0, "hides the buttons that closed it");
    g_Pad.buttons = 0;
    PlayFrame();
    g_Pad.buttons = HidNpadButton_B;
    PlayFrame();
    Check(ReadPad().buttons == HidNpadButton_B, "the game gets its input back");
    g_Pad.buttons = 0;
    PlayFrame();

    // the controller turns off while the button that closes the menu is down, and the game looks for another one
    PressSticks();
    g_Pad.buttons = BothSticks;
    PlayFrame();
    g_Game.Player = 1;
    PlayFrames(60);
    g_Game.Player = 0;
    g_Pad.buttons = HidNpadButton_B;
    Check(ReadPad().buttons == HidNpadButton_B, "a controller that is gone doesn't keep the input");
    g_Pad.buttons = 0;
    PlayFrame();

    TestHud();
    TestPause();
    TestTouch();
    TestMouse();
    TestMenuButtons();
    TestCloseMenu();
    TestBrokenImages();
    TestBlending();
    TestImages();

    MakeWindow(1920, 1080, 0x7FFF);
    PressSticks();
    Check(strstr(Mod_GetLog(), "format") != nullptr, "says that it can't draw into the game's picture");
    Overlay_Log("from a hook");
    Check(strstr(Mod_GetLog(), "format") != nullptr, "also after something else was logged");
    g_Pad.buttons = HidNpadButton_B;
    PlayFrame();
    Check(ReadPad().buttons == HidNpadButton_B, "the game keeps its input then");

    MakeWindow(1920, 1080, NvnFormat_RGBA8);
    Overlay_SetHudShown(true);
    PressSticks();
    Overlay_Stop();
    const bool is_gone = IsUntouched(PlayFrames(2));
    g_Pad.buttons = BothSticks;
    Check(is_gone && IsUntouched(PlayFrames(2)), "nothing is shown anymore after it was stopped");
    Check(ReadPad().buttons == BothSticks, "and the game gets the sticks");
    g_Pad.buttons = 0;
    PlayFrames(2);
    g_Pad.buttons = HidNpadButton_B;
    PlayFrame();
    Check(ReadPad().buttons == HidNpadButton_B, "and all other input");

    // that it was stopped is only forgotten here
    g_Overlay.StopRequested = false;
    Overlay_SetHudShown(false);
    g_Fake.IsBroken = true;
    g_Game.Device = (NvnDevice*)0x6000;
    MakeWindow(1920, 1080, NvnFormat_RGBA8);
    PressSticks();
    Check(IsUntouched(PlayFrame()) && strstr(Mod_GetLog(), "can't draw") != nullptr, "says that the gpu can't draw");
    g_Pad.buttons = HidNpadButton_B;
    PlayFrame();
    Check(ReadPad().buttons == HidNpadButton_B, "and the game goes on");
    Check(g_Game.HasController, "the game always sees which controllers are connected");
    return CheckResult();
}
