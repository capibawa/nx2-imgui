// the parts of nvn that are used here and in src/mod. it's in the game, which looks up its functions by name
#pragma once
#include <stddef.h>
#include <stdint.h>

struct NvnDevice;
struct NvnQueue;
struct NvnWindow;
struct NvnWindowBuilder;

// larger than nvn needs, which depends on its version
template <int> struct alignas(16) NvnObject { char Data[0x200]; };
using NvnMemoryPool        = NvnObject<0>;
using NvnMemoryPoolBuilder = NvnObject<1>;
using NvnTexture           = NvnObject<2>;
using NvnTextureBuilder    = NvnObject<3>;
using NvnCommandBuffer     = NvnObject<4>;
using NvnSync              = NvnObject<5>;

struct NvnRect { int X, Y, Width, Height; };
struct NvnCopyRegion { int X, Y, Z, Width, Height, Depth; };

enum NvnFormat : int
{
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
    NvnTextureTarget_2D            = 1,
    NvnBarrier_OrderPrimitives     = 0x1,
    NvnBarrier_OrderFragments      = 0x2,
    NvnBarrier_InvalidateTexture   = 0x10,
    NvnCopyFlags_LinearFilter      = 0x1,
    NvnSyncCondition_AllCommands   = 0,
    NvnSyncWaitResult_TimedOut     = 2,
    NvnWindowOrigin_LowerLeft      = 0,
};

using NvnGetProcAddress = void* (*)(const NvnDevice*, const char* name);

struct NvnFunctions
{
    int      (*DeviceGetWindowOriginMode)(const NvnDevice*);
    void     (*WindowGetCrop)(const NvnWindow*, NvnRect* out);
    void     (*QueueSubmitCommands)(NvnQueue*, int count, const uint64_t* commands);
    void     (*QueueFenceSync)(NvnQueue*, NvnSync*, int condition, int flags);
    uint8_t  (*SyncInitialize)(NvnSync*, NvnDevice*);
    void     (*SyncFinalize)(NvnSync*);
    int      (*SyncWait)(const NvnSync*, uint64_t timeout_ns);
    void     (*MemoryPoolBuilderSetDevice)(NvnMemoryPoolBuilder*, NvnDevice*);
    void     (*MemoryPoolBuilderSetDefaults)(NvnMemoryPoolBuilder*);
    void     (*MemoryPoolBuilderSetFlags)(NvnMemoryPoolBuilder*, int flags);
    void     (*MemoryPoolBuilderSetStorage)(NvnMemoryPoolBuilder*, void* memory, size_t size);
    uint8_t  (*MemoryPoolInitialize)(NvnMemoryPool*, const NvnMemoryPoolBuilder*);
    void     (*MemoryPoolFinalize)(NvnMemoryPool*);
    uint64_t (*MemoryPoolGetBufferAddress)(const NvnMemoryPool*);
    void     (*TextureBuilderSetDevice)(NvnTextureBuilder*, NvnDevice*);
    void     (*TextureBuilderSetDefaults)(NvnTextureBuilder*);
    void     (*TextureBuilderSetTarget)(NvnTextureBuilder*, int target);
    void     (*TextureBuilderSetFormat)(NvnTextureBuilder*, int format);
    void     (*TextureBuilderSetSize2D)(NvnTextureBuilder*, int width, int height);
    size_t   (*TextureBuilderGetStorageSize)(const NvnTextureBuilder*);
    void     (*TextureBuilderSetStorage)(NvnTextureBuilder*, NvnMemoryPool*, ptrdiff_t offset);
    uint8_t  (*TextureInitialize)(NvnTexture*, const NvnTextureBuilder*);
    void     (*TextureFinalize)(NvnTexture*);
    int      (*TextureGetWidth)(const NvnTexture*);
    int      (*TextureGetHeight)(const NvnTexture*);
    int      (*TextureGetFormat)(const NvnTexture*);
    uint8_t  (*CommandBufferInitialize)(NvnCommandBuffer*, NvnDevice*);
    void     (*CommandBufferFinalize)(NvnCommandBuffer*);
    void     (*CommandBufferAddCommandMemory)(NvnCommandBuffer*, const NvnMemoryPool*, ptrdiff_t offset, size_t size);
    void     (*CommandBufferAddControlMemory)(NvnCommandBuffer*, void* memory, size_t size);
    void     (*CommandBufferBeginRecording)(NvnCommandBuffer*);
    uint64_t (*CommandBufferEndRecording)(NvnCommandBuffer*);
    void     (*CommandBufferBarrier)(NvnCommandBuffer*, int barrier);
    void     (*CommandBufferCopyBufferToTexture)(NvnCommandBuffer*, uint64_t address, const NvnTexture*, const void* view, const NvnCopyRegion*, int flags);
    void     (*CommandBufferCopyTextureToTexture)(NvnCommandBuffer*, const NvnTexture* from, const void* from_view, const NvnCopyRegion*,
                                                  const NvnTexture* to, const void* to_view, const NvnCopyRegion*, int flags);
};
