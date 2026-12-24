// the parts of nvn that are used here and in src/mod. it's in the game, which looks up its functions by name
#pragma once
#include <stddef.h>
#include <stdint.h>

struct NvnDevice;
struct NvnWindow;
struct NvnWindowBuilder;

// larger than nvn needs, which depends on its version
struct alignas(16) NvnQueue { char Data[0x3000]; };
template <int> struct alignas(16) NvnObject { char Data[0x200]; };
using NvnMemoryPool        = NvnObject<0>;
using NvnMemoryPoolBuilder = NvnObject<1>;
using NvnTexture           = NvnObject<2>;
using NvnTextureBuilder    = NvnObject<3>;
using NvnCommandBuffer     = NvnObject<4>;
using NvnSync              = NvnObject<5>;
using NvnQueueBuilder      = NvnObject<6>;
using NvnProgram           = NvnObject<7>;
using NvnTextureView       = NvnObject<8>;
using NvnTexturePool       = NvnObject<9>;
using NvnSampler           = NvnObject<10>;
using NvnSamplerBuilder    = NvnObject<11>;
using NvnSamplerPool       = NvnObject<12>;
using NvnPolygonState      = NvnObject<13>;
using NvnColorState        = NvnObject<14>;
using NvnChannelMaskState  = NvnObject<15>;
using NvnDepthStencilState = NvnObject<16>;
using NvnBlendState        = NvnObject<17>;
using NvnMultisampleState  = NvnObject<18>;

// nvn takes arrays of these two, so their size has to be right
struct NvnVertexAttribState { uint32_t Data; };
struct NvnVertexStreamState { uint32_t Data[2]; };

struct NvnRect { int X, Y, Width, Height; };
struct NvnQueueError { uint64_t Address; uint32_t Access; }; // only if the gpu used memory that it can't
struct NvnCopyRegion { int X, Y, Z, Width, Height, Depth; };

// describes a shader for the gpu of the switch 2. nvn refuses other values than these in the first five.
// what isn't used here is 0
struct alignas(8) NvnShaderControl
{
    uint32_t Magic = 0x98761234;
    uint32_t CodeVersion = 201, Version = 0;
    uint16_t Architecture = 0x170, Implementation = 0xE;
    uint32_t Unused10[8];
    uint32_t Size = 0xD0, Unused34;
    // in bytes from the shader's start, which is its header
    uint32_t CodeEnd, ConstantsSize, ConstantsStart, TotalSize, Entry;
    uint32_t RegisterCount, ScratchSize;
    uint8_t  Unused54[2], Stage, Unused57[11], ColorTargets, Unused63[0x35];
    uint32_t End98 = 0xD0; // of the control, where optional parts would start
    uint8_t  Unused9C[11], HasNewFeedback = 1, UnusedA8[0x14];
    uint32_t EndBC = 0xD0, UnusedC0, EndC4 = 0xD0, EndC8 = 0xD0, UnusedCC;
    uint8_t  Newer[8]; // of later versions. nvn wants one of them to be 0 for this one too
};
static_assert(sizeof(NvnShaderControl) == 0xD8 && offsetof(NvnShaderControl, CodeEnd) == 0x38 && offsetof(NvnShaderControl, Stage) == 0x56 &&
              offsetof(NvnShaderControl, ColorTargets) == 0x62 && offsetof(NvnShaderControl, End98) == 0x98 &&
              offsetof(NvnShaderControl, HasNewFeedback) == 0xA7 && offsetof(NvnShaderControl, EndC8) == 0xC8);

struct NvnShader
{
    uint64_t                Address;
    const NvnShaderControl* Control;
};

enum NvnFormat : int
{
    NvnFormat_R8          = 0x01,
    NvnFormat_RG32F       = 0x16,
    NvnFormat_RGBA8       = 0x25,
    NvnFormat_RGBA16F     = 0x29,
    NvnFormat_RGBX8_SRGB  = 0x37,
    NvnFormat_RGBA8_SRGB  = 0x38,
    NvnFormat_RGB10A2     = 0x3D,
    NvnFormat_RGBX8       = 0x6D,
    NvnFormat_RGBX16F     = 0x71,
    NvnFormat_BGRX8       = 0x99,
    NvnFormat_BGRA8       = 0x9A,
    NvnFormat_BGRX8_SRGB  = 0x9B,
    NvnFormat_BGRA8_SRGB  = 0x9C,
};

enum
{
    NvnMemoryPoolFlags_CpuUncached = 0x2,
    NvnMemoryPoolFlags_GpuCached   = 0x20,
    NvnMemoryPoolFlags_ShaderCode  = 0x40,
    NvnQueueFlags_NoInterlock      = 0x1,
    NvnQueueFlags_NoZcull          = 0x2,
    NvnTextureTarget_2D            = 1,
    NvnSwizzle_One                 = 1,
    NvnSwizzle_Red                 = 2,
    NvnFilter_Linear               = 1,
    NvnWrapMode_ClampToEdge        = 7,
    NvnBlend_One                   = 2,
    NvnBlend_SrcAlpha              = 5,
    NvnBlend_OneMinusSrcAlpha      = 6,
    NvnStage_Vertex                = 0,
    NvnStage_Fragment              = 1,
    NvnStageBits_Graphics          = 0x3, // without the stages that aren't used here
    NvnPrimitive_Triangles         = 4,
    NvnIndexType_16Bit             = 1,
    NvnBarrier_OrderPrimitives     = 0x1,
    NvnBarrier_OrderFragments      = 0x2,
    NvnBarrier_InvalidateTexture   = 0x10,
    NvnBarrier_InvalidateShader    = 0x20,
    NvnBarrier_InvalidateIds       = 0x40, // of textures and samplers
    NvnSyncCondition_AllCommands   = 0,
    NvnSyncWaitResult_TimedOut     = 2, // higher ones are errors
    NvnWindowOrigin_LowerLeft      = 0,
};

using NvnGetProcAddress = void* (*)(const NvnDevice*, const char* name);

// what they return, their name without nvn, and what they take
#define NVN_FUNCTIONS(F) \
    F(int, DeviceGetWindowOriginMode, (const NvnDevice*)) \
    F(uint64_t, DeviceGetTextureHandle, (const NvnDevice*, int texture_id, int sampler_id)) \
    F(void, WindowGetCrop, (const NvnWindow*, NvnRect* out)) \
    F(void, QueueBuilderSetDevice, (NvnQueueBuilder*, NvnDevice*)) \
    F(void, QueueBuilderSetDefaults, (NvnQueueBuilder*)) \
    F(void, QueueBuilderSetFlags, (NvnQueueBuilder*, int flags)) \
    F(size_t, QueueBuilderGetQueueMemorySize, (const NvnQueueBuilder*)) \
    F(void, QueueBuilderSetQueueMemory, (NvnQueueBuilder*, void* memory, size_t size)) \
    F(uint8_t, QueueInitialize, (NvnQueue*, const NvnQueueBuilder*)) \
    F(void, QueueFinalize, (NvnQueue*)) \
    F(void, QueueSubmitCommands, (NvnQueue*, int count, const uint64_t* commands)) \
    F(void, QueueFenceSync, (NvnQueue*, NvnSync*, int condition, int flags)) \
    F(uint8_t, QueueWaitSync, (NvnQueue*, const NvnSync*)) \
    F(void, QueueFlush, (NvnQueue*)) \
    F(int, QueueGetError, (NvnQueue*, NvnQueueError* out)) \
    F(uint8_t, SyncInitialize, (NvnSync*, NvnDevice*)) \
    F(void, SyncFinalize, (NvnSync*)) \
    F(int, SyncWait, (const NvnSync*, uint64_t timeout_ns)) \
    F(void, MemoryPoolBuilderSetDevice, (NvnMemoryPoolBuilder*, NvnDevice*)) \
    F(void, MemoryPoolBuilderSetDefaults, (NvnMemoryPoolBuilder*)) \
    F(void, MemoryPoolBuilderSetFlags, (NvnMemoryPoolBuilder*, int flags)) \
    F(void, MemoryPoolBuilderSetStorage, (NvnMemoryPoolBuilder*, void* memory, size_t size)) \
    F(uint8_t, MemoryPoolInitialize, (NvnMemoryPool*, const NvnMemoryPoolBuilder*)) \
    F(void, MemoryPoolFinalize, (NvnMemoryPool*)) \
    F(uint64_t, MemoryPoolGetBufferAddress, (const NvnMemoryPool*)) \
    F(uint8_t, ProgramInitialize, (NvnProgram*, NvnDevice*)) \
    F(void, ProgramFinalize, (NvnProgram*)) \
    F(uint8_t, ProgramSetShaders, (NvnProgram*, int count, const NvnShader*)) \
    F(void, TextureBuilderSetDevice, (NvnTextureBuilder*, NvnDevice*)) \
    F(void, TextureBuilderSetDefaults, (NvnTextureBuilder*)) \
    F(void, TextureBuilderSetTarget, (NvnTextureBuilder*, int target)) \
    F(void, TextureBuilderSetFormat, (NvnTextureBuilder*, int format)) \
    F(void, TextureBuilderSetSize2D, (NvnTextureBuilder*, int width, int height)) \
    F(void, TextureBuilderSetSwizzle, (NvnTextureBuilder*, int r, int g, int b, int a)) \
    F(size_t, TextureBuilderGetStorageSize, (const NvnTextureBuilder*)) \
    F(void, TextureBuilderSetStorage, (NvnTextureBuilder*, NvnMemoryPool*, ptrdiff_t offset)) \
    F(uint8_t, TextureInitialize, (NvnTexture*, const NvnTextureBuilder*)) \
    F(void, TextureFinalize, (NvnTexture*)) \
    F(int, TextureGetWidth, (const NvnTexture*)) \
    F(int, TextureGetHeight, (const NvnTexture*)) \
    F(int, TextureGetFormat, (const NvnTexture*)) \
    F(void, TextureViewSetDefaults, (NvnTextureView*)) \
    F(void, TextureViewSetFormat, (NvnTextureView*, int format)) \
    F(uint8_t, TexturePoolInitialize, (NvnTexturePool*, const NvnMemoryPool*, ptrdiff_t offset, int count)) \
    F(void, TexturePoolFinalize, (NvnTexturePool*)) \
    F(void, TexturePoolRegisterTexture, (const NvnTexturePool*, int id, const NvnTexture*, const NvnTextureView*)) \
    F(void, SamplerBuilderSetDevice, (NvnSamplerBuilder*, NvnDevice*)) \
    F(void, SamplerBuilderSetDefaults, (NvnSamplerBuilder*)) \
    F(void, SamplerBuilderSetMinMagFilter, (NvnSamplerBuilder*, int min, int mag)) \
    F(void, SamplerBuilderSetWrapMode, (NvnSamplerBuilder*, int s, int t, int r)) \
    F(uint8_t, SamplerInitialize, (NvnSampler*, const NvnSamplerBuilder*)) \
    F(void, SamplerFinalize, (NvnSampler*)) \
    F(uint8_t, SamplerPoolInitialize, (NvnSamplerPool*, const NvnMemoryPool*, ptrdiff_t offset, int count)) \
    F(void, SamplerPoolFinalize, (NvnSamplerPool*)) \
    F(void, SamplerPoolRegisterSampler, (const NvnSamplerPool*, int id, const NvnSampler*)) \
    F(void, PolygonStateSetDefaults, (NvnPolygonState*)) \
    F(void, ColorStateSetDefaults, (NvnColorState*)) \
    F(void, ColorStateSetBlendEnable, (NvnColorState*, int target, uint8_t enable)) \
    F(void, ChannelMaskStateSetDefaults, (NvnChannelMaskState*)) \
    F(void, DepthStencilStateSetDefaults, (NvnDepthStencilState*)) \
    F(void, BlendStateSetDefaults, (NvnBlendState*)) \
    F(void, BlendStateSetBlendFunc, (NvnBlendState*, int src, int dst, int src_alpha, int dst_alpha)) \
    F(void, MultisampleStateSetDefaults, (NvnMultisampleState*)) \
    F(void, VertexAttribStateSetDefaults, (NvnVertexAttribState*)) \
    F(void, VertexAttribStateSetFormat, (NvnVertexAttribState*, int format, ptrdiff_t offset)) \
    F(void, VertexStreamStateSetDefaults, (NvnVertexStreamState*)) \
    F(void, VertexStreamStateSetStride, (NvnVertexStreamState*, ptrdiff_t stride)) \
    F(uint8_t, CommandBufferInitialize, (NvnCommandBuffer*, NvnDevice*)) \
    F(void, CommandBufferFinalize, (NvnCommandBuffer*)) \
    F(void, CommandBufferAddCommandMemory, (NvnCommandBuffer*, const NvnMemoryPool*, ptrdiff_t offset, size_t size)) \
    F(void, CommandBufferAddControlMemory, (NvnCommandBuffer*, void* memory, size_t size)) \
    F(void, CommandBufferBeginRecording, (NvnCommandBuffer*)) \
    F(uint64_t, CommandBufferEndRecording, (NvnCommandBuffer*)) \
    F(void, CommandBufferBarrier, (NvnCommandBuffer*, int barrier)) \
    F(void, CommandBufferCopyBufferToTexture, (NvnCommandBuffer*, uint64_t address, const NvnTexture*, const NvnTextureView*, \
        const NvnCopyRegion*, int flags)) \
    F(void, CommandBufferSetTexturePool, (NvnCommandBuffer*, const NvnTexturePool*)) \
    F(void, CommandBufferSetSamplerPool, (NvnCommandBuffer*, const NvnSamplerPool*)) \
    F(void, CommandBufferSetRenderTargets, (NvnCommandBuffer*, int count, const NvnTexture* const*, const NvnTextureView* const*, \
        const NvnTexture* depth, const NvnTextureView* depth_view)) \
    F(void, CommandBufferSetViewport, (NvnCommandBuffer*, int x, int y, int width, int height)) \
    F(void, CommandBufferSetScissor, (NvnCommandBuffer*, int x, int y, int width, int height)) \
    F(void, CommandBufferBindProgram, (NvnCommandBuffer*, const NvnProgram*, int stage_bits)) \
    F(void, CommandBufferBindPolygonState, (NvnCommandBuffer*, const NvnPolygonState*)) \
    F(void, CommandBufferBindColorState, (NvnCommandBuffer*, const NvnColorState*)) \
    F(void, CommandBufferBindChannelMaskState, (NvnCommandBuffer*, const NvnChannelMaskState*)) \
    F(void, CommandBufferBindDepthStencilState, (NvnCommandBuffer*, const NvnDepthStencilState*)) \
    F(void, CommandBufferBindBlendState, (NvnCommandBuffer*, const NvnBlendState*)) \
    F(void, CommandBufferBindMultisampleState, (NvnCommandBuffer*, const NvnMultisampleState*)) \
    F(void, CommandBufferBindVertexAttribState, (NvnCommandBuffer*, int count, const NvnVertexAttribState*)) \
    F(void, CommandBufferBindVertexStreamState, (NvnCommandBuffer*, int count, const NvnVertexStreamState*)) \
    F(void, CommandBufferBindVertexBuffer, (NvnCommandBuffer*, int index, uint64_t address, size_t size)) \
    F(void, CommandBufferBindUniformBuffer, (NvnCommandBuffer*, int stage, int index, uint64_t address, size_t size)) \
    F(void, CommandBufferBindTexture, (NvnCommandBuffer*, int stage, int index, uint64_t handle)) \
    F(void, CommandBufferDrawElementsBaseVertex, (NvnCommandBuffer*, int primitive, int index_type, int count, uint64_t indices, int first_vertex))

struct NvnFunctions
{
#define NVN_POINTER(type, name, arguments) type (*name) arguments;
    NVN_FUNCTIONS(NVN_POINTER)
#undef NVN_POINTER
};
