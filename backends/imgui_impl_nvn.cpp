#define IMGUI_DEFINE_MATH_OPERATORS
#include "../src/common/raster.h"
#include "imgui_impl_nvn.h"
#include "imgui_internal.h"
#include <math.h>
#include <string.h>

static constexpr int    MinHeight = 720, MaxHeight = 1080; // of our picture
static constexpr int    FrameCount = 4;                         // a window can't have more pictures
static constexpr int    MaxUploads = MaxHeight / RasterTileSize + 1;
static constexpr size_t UploadAlignment = 64;

// what is in the memory that the gpu can reach
static constexpr size_t UploadSize = 0x800000, TextureSize = 0x900000, CommandSize = 0x20000, ControlSize = 0x4000;
static constexpr size_t TextureAt = 0, UploadAt = TextureAt + TextureSize, CommandsAt = UploadAt + UploadSize;
static constexpr size_t MemorySize = CommandsAt + FrameCount * CommandSize;
static constexpr int GetWidth(int height) { return height * 16 / 9; }
static_assert(UploadSize >= GetWidth(MaxHeight) * MaxHeight * sizeof(uint32_t) + MaxUploads * UploadAlignment);

// a part that is shown, in pixels of our picture
struct Area
{
    int X0, Y0, X1, Y1;
};

// a part of our picture that changed
struct Upload
{
    size_t        Offset;
    NvnCopyRegion Region;
};

struct Frame
{
    NvnSync Done;
    bool    HasSync, WasUsed;
    alignas(16) char Control[ControlSize];
};

static struct
{
    NvnFunctions     Nvn;
    NvnDevice*       Device;
    NvnMemoryPool    Pool;
    NvnCommandBuffer Commands;
    bool             HasPool, HasCommands;
    Frame            Frames[FrameCount];
    int              NextFrame;

    const NvnTexture* Picture; // the game's
    NvnRect          View;
    int              Format, HdrNits;
    bool             IsFlipped; // the first row is at the bottom

    NvnTexture       Texture; // ours, in the format of the game's
    bool             HasTexture;
    RasterTarget     Target; // can be smaller than the texture
    RasterContent    Content, NewContent;
    bool             IsEmpty;
    Area             Areas[ImGui_ImplNvn_MaxAreas];
    int              AreaCount;
    uint64_t         Red[256], Green[256], Blue[256], Alpha; // for its format
    bool             Is64Bit;
    Upload           Uploads[MaxUploads];
    int              UploadCount;
    const Frame*     UploadFrame; // the gpu reads the uploads during this one, or null
} g_State;

alignas(0x1000) static char g_Memory[MemorySize];
static uint32_t g_Pixels[GetWidth(MaxHeight) * MaxHeight];

const char* ImGui_ImplNvn_Init(NvnDevice* device, NvnGetProcAddress get_function)
{
    auto& s = g_State;
    NvnFunctions& nvn = s.Nvn;
#define LOAD(name) if ((nvn.name = (decltype(nvn.name))get_function(device, "nvn" #name)) == nullptr) return "the game's nvn doesn't have nvn" #name
    LOAD(DeviceGetWindowOriginMode);
    LOAD(WindowGetCrop);
    LOAD(QueueSubmitCommands);
    LOAD(QueueFenceSync);
    LOAD(SyncInitialize);
    LOAD(SyncFinalize);
    LOAD(SyncWait);
    LOAD(MemoryPoolBuilderSetDevice);
    LOAD(MemoryPoolBuilderSetDefaults);
    LOAD(MemoryPoolBuilderSetFlags);
    LOAD(MemoryPoolBuilderSetStorage);
    LOAD(MemoryPoolInitialize);
    LOAD(MemoryPoolFinalize);
    LOAD(MemoryPoolGetBufferAddress);
    LOAD(TextureBuilderSetDevice);
    LOAD(TextureBuilderSetDefaults);
    LOAD(TextureBuilderSetTarget);
    LOAD(TextureBuilderSetFormat);
    LOAD(TextureBuilderSetSize2D);
    LOAD(TextureBuilderGetStorageSize);
    LOAD(TextureBuilderSetStorage);
    LOAD(TextureInitialize);
    LOAD(TextureFinalize);
    LOAD(TextureGetWidth);
    LOAD(TextureGetHeight);
    LOAD(TextureGetFormat);
    LOAD(CommandBufferInitialize);
    LOAD(CommandBufferFinalize);
    LOAD(CommandBufferAddCommandMemory);
    LOAD(CommandBufferAddControlMemory);
    LOAD(CommandBufferBeginRecording);
    LOAD(CommandBufferEndRecording);
    LOAD(CommandBufferBarrier);
    LOAD(CommandBufferCopyBufferToTexture);
    LOAD(CommandBufferCopyTextureToTexture);
#undef LOAD
    s.Device = device;

    NvnMemoryPoolBuilder builder;
    nvn.MemoryPoolBuilderSetDefaults(&builder); // also forgets the device
    nvn.MemoryPoolBuilderSetDevice(&builder, device);
    nvn.MemoryPoolBuilderSetFlags(&builder, NvnMemoryPoolFlags_CpuUncached | NvnMemoryPoolFlags_GpuCached);
    nvn.MemoryPoolBuilderSetStorage(&builder, g_Memory, sizeof(g_Memory));
    s.HasPool = nvn.MemoryPoolInitialize(&s.Pool, &builder);
    if (!s.HasPool)
        return "nvn can't use our memory";
    s.HasCommands = nvn.CommandBufferInitialize(&s.Commands, device);
    if (!s.HasCommands)
        return "nvn can't make a command buffer";
    for (Frame& frame : s.Frames)
    {
        frame.HasSync = nvn.SyncInitialize(&frame.Done, device);
        if (!frame.HasSync)
            return "nvn can't make a sync";
    }
    return nullptr;
}

static void WaitForFrame(Frame& frame)
{
    if (frame.WasUsed)
        g_State.Nvn.SyncWait(&frame.Done, UINT64_MAX);
    frame.WasUsed = false;
    if (g_State.UploadFrame == &frame)
        g_State.UploadFrame = nullptr;
}

void ImGui_ImplNvn_Shutdown()
{
    auto& s = g_State;
    for (Frame& frame : s.Frames)
    {
        WaitForFrame(frame);
        if (frame.HasSync)
            s.Nvn.SyncFinalize(&frame.Done);
        frame.HasSync = false;
    }
    if (s.HasTexture)
        s.Nvn.TextureFinalize(&s.Texture);
    if (s.HasCommands)
        s.Nvn.CommandBufferFinalize(&s.Commands);
    if (s.HasPool)
        s.Nvn.MemoryPoolFinalize(&s.Pool);
    s.HasTexture = s.HasCommands = s.HasPool = false;
    s.Target = {};
}

// of a color from 0 to 1, as hdr10 stores it
static float EncodePq(float linear, int nits)
{
    const float y = powf(linear * nits / 10000, 0.1593017578125f);
    return powf((0.8359375f + 18.8515625f * y) / (1 + 18.6875f * y), 78.84375f);
}

static uint64_t ToHalfFloat(float v)
{
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    // almost black
    return v < 1.0f / (1 << 14) ? 0 : (bits >> 13) - ((127 - 15) << 10);
}

// false if the format isn't known
static bool SetEncoding(int format, int hdr_nits)
{
    auto& s = g_State;
    s.Is64Bit = format == NvnFormat_RGBA16F || format == NvnFormat_RGBX16F;
    int red = 0, green = 8, blue = 16;
    switch (format)
    {
        case NvnFormat_RGBA8:
        case NvnFormat_RGBX8:
        case NvnFormat_RGBA8_SRGB:
        case NvnFormat_RGBX8_SRGB:
            break;
        case NvnFormat_BGRA8:
        case NvnFormat_BGRX8:
        case NvnFormat_BGRA8_SRGB:
        case NvnFormat_BGRX8_SRGB:
            red = 16;
            blue = 0;
            break;
        case NvnFormat_RGB10A2:
            green = 10;
            blue = 20;
            break;
        case NvnFormat_RGBA16F:
        case NvnFormat_RGBX16F:
            green = 16;
            blue = 32;
            break;
        default:
            return false;
    }
    for (int i = 0; i < 256; i++)
    {
        const float linear = powf(i / 255.0f, 2.2f);
        uint64_t v = i;
        if (format == NvnFormat_RGB10A2)
            v = lroundf((hdr_nits != 0 ? EncodePq(linear, hdr_nits) : i / 255.0f) * 1023);
        else if (s.Is64Bit)
            v = ToHalfFloat(hdr_nits != 0 ? linear * hdr_nits / 80 : linear);
        s.Red[i] = v << red;
        s.Green[i] = v << green;
        s.Blue[i] = v << blue;
    }
    s.Alpha = s.Is64Bit ? ToHalfFloat(1) << 48 : format == NvnFormat_RGB10A2 ? 3u << 30 : 0xFFu << 24;
    return true;
}

static const char* MakeTexture()
{
    auto& s = g_State;
    const NvnFunctions& nvn = s.Nvn;
    for (Frame& frame : s.Frames)
        WaitForFrame(frame);
    if (s.HasTexture)
        nvn.TextureFinalize(&s.Texture);
    s.HasTexture = false;

    NvnTextureBuilder builder;
    nvn.TextureBuilderSetDefaults(&builder);
    nvn.TextureBuilderSetDevice(&builder, s.Device);
    nvn.TextureBuilderSetTarget(&builder, NvnTextureTarget_2D);
    nvn.TextureBuilderSetFormat(&builder, s.Format);
    const int height = s.Is64Bit ? MinHeight : MaxHeight;
    nvn.TextureBuilderSetSize2D(&builder, GetWidth(height), height);
    if (nvn.TextureBuilderGetStorageSize(&builder) > TextureSize)
        return "our texture needs more memory than expected";
    nvn.TextureBuilderSetStorage(&builder, &s.Pool, TextureAt);
    if (!nvn.TextureInitialize(&s.Texture, &builder))
        return "nvn can't make our texture";
    s.HasTexture = true;
    return nullptr;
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
        s.Format = format;
        s.HdrNits = hdr_nits;
        s.Target = {}; // the colors have to be encoded again
    }
    if (s.Target.Height == 0)
    {
        if (!SetEncoding(format, hdr_nits))
            return "the game's picture has a format that isn't supported";
        if (const char* error = MakeTexture())
            return error;
    }
    // with larger pixels there is only memory for the smaller one. no others, as games can change theirs all the time
    const int height = s.Is64Bit || s.View.Height <= MinHeight ? MinHeight : MaxHeight;
    if (s.Target.Height != height)
    {
        s.Target = { g_Pixels, GetWidth(height), height };
        memset(g_Pixels, 0, sizeof(g_Pixels));
        s.Content = {};
        s.AreaCount = 0;
        s.IsEmpty = true;
    }
    return nullptr;
}

ImVec2 ImGui_ImplNvn_GetSize() { return ImVec2((float)g_State.Target.Width, (float)g_State.Target.Height); }

bool ImGui_ImplNvn_IsEmpty() { return g_State.IsEmpty; }

bool ImGui_ImplNvn_CanDraw()
{
    auto& s = g_State;
    if (s.UploadFrame != nullptr && s.Nvn.SyncWait(&s.UploadFrame->Done, 0) != NvnSyncWaitResult_TimedOut)
        s.UploadFrame = nullptr;
    return s.UploadFrame == nullptr;
}

template <typename T> static void EncodeRow(T* out, const uint32_t* in, int count)
{
    const auto& s = g_State;
    for (int x = 0; x < count; x++)
    {
        const uint32_t color = in[x], alpha = color >> 24;
        uint32_t r = color & 0xFF, g = color >> 8 & 0xFF, b = color >> 16 & 0xFF;
        // on black, as what is behind can't be seen
        if (alpha != 0xFF)
        {
            r = r * alpha / 0xFF;
            g = g * alpha / 0xFF;
            b = b * alpha / 0xFF;
        }
        out[x] = (T)(s.Red[r] | s.Green[g] | s.Blue[b] | s.Alpha);
    }
}

static void AddUpload(size_t* offset, int x0, int y0, int x1, int y1)
{
    auto& s = g_State;
    const int width = x1 - x0;
    const size_t row_size = width * (s.Is64Bit ? sizeof(uint64_t) : sizeof(uint32_t));
    s.Uploads[s.UploadCount++] = { *offset, { x0, s.IsFlipped ? s.Target.Height - y1 : y0, 0, width, y1 - y0, 1 } };
    for (int row = 0; row < y1 - y0; row++)
    {
        const uint32_t* in = s.Target.Pixels + (size_t)(s.IsFlipped ? y1 - 1 - row : y0 + row) * s.Target.Width + x0;
        char* out = g_Memory + UploadAt + *offset + row * row_size;
        if (s.Is64Bit)
            EncodeRow((uint64_t*)out, in, width);
        else
            EncodeRow((uint32_t*)out, in, width);
    }
    *offset += (row_size * (y1 - y0) + UploadAlignment - 1) & ~(UploadAlignment - 1);
}

static void SetAreas(const ImVec4* areas, int count)
{
    auto& s = g_State;
    const float scale = s.Target.Height / 720.0f;
    const ImVec2 size = ImGui_ImplNvn_GetSize();
    s.AreaCount = 0;
    for (const ImVec4* area = areas; area < areas + count; area++)
    {
        // the same pixels that the raster gives it
        const ImVec2 pos = ImFloor(ImVec2(area->x, area->y) * scale);
        const ImVec2 end = pos + ImFloor(ImVec2(area->z - area->x, area->w - area->y) * scale + ImVec2(0.49f, 0.49f));
        const ImVec2 min = ImMax(pos, ImVec2(0, 0)), max = ImMin(end, size);
        if (min.x < max.x && min.y < max.y)
            s.Areas[s.AreaCount++] = { (int)min.x, (int)min.y, (int)max.x, (int)max.y };
    }
}

void ImGui_ImplNvn_RenderDrawData(const ImDrawData* draw_data, const ImVec4* areas, int count)
{
    auto& s = g_State;
    IM_ASSERT(count <= ImGui_ImplNvn_MaxAreas);
    SetAreas(areas, count);
    const RasterScene scene = Raster_GetScene(draw_data);
    Raster_GetContent(s.Target, scene, &s.NewContent);
    const RasterChanges changes = Raster_Draw(s.Target, scene, s.Content, s.NewContent);
    s.Content = s.NewContent;
    s.IsEmpty = false;
    s.UploadCount = 0;
    size_t offset = 0;
    Raster_ForEachChange(s.Target, changes, [&](int x0, int y0, int x1, int y1) { AddUpload(&offset, x0, y0, x1, y1); });
}

void ImGui_ImplNvn_Show(NvnQueue* queue)
{
    auto& s = g_State;
    const NvnFunctions& nvn = s.Nvn;
    if (s.AreaCount == 0 && s.UploadCount == 0)
        return;
    const int index = s.NextFrame++ % FrameCount;
    Frame& frame = s.Frames[index];
    // the game can't be that far ahead, so this doesn't take long
    WaitForFrame(frame);

    static constexpr int order = NvnBarrier_OrderPrimitives | NvnBarrier_OrderFragments | NvnBarrier_InvalidateTexture;
    nvn.CommandBufferAddCommandMemory(&s.Commands, &s.Pool, CommandsAt + index * CommandSize, CommandSize);
    nvn.CommandBufferAddControlMemory(&s.Commands, frame.Control, sizeof(frame.Control));
    nvn.CommandBufferBeginRecording(&s.Commands);
    nvn.CommandBufferBarrier(&s.Commands, order);
    if (s.UploadCount > 0)
    {
        const uint64_t address = nvn.MemoryPoolGetBufferAddress(&s.Pool) + UploadAt;
        for (const Upload* upload = s.Uploads; upload < s.Uploads + s.UploadCount; upload++)
            nvn.CommandBufferCopyBufferToTexture(&s.Commands, address + upload->Offset, &s.Texture, nullptr, &upload->Region, 0);
        nvn.CommandBufferBarrier(&s.Commands, order);
        s.UploadCount = 0;
        s.UploadFrame = &frame;
    }
    for (const Area* area = s.Areas; area < s.Areas + s.AreaCount; area++)
    {
        const int y0 = s.IsFlipped ? s.Target.Height - area->Y1 : area->Y0;
        const int y1 = s.IsFlipped ? s.Target.Height - area->Y0 : area->Y1;
        const auto scale_x = [&](int x) { return x * s.View.Width / s.Target.Width; };
        const auto scale_y = [&](int y) { return y * s.View.Height / s.Target.Height; };
        const NvnCopyRegion from = { area->X0, y0, 0, area->X1 - area->X0, y1 - y0, 1 };
        const NvnCopyRegion to = { s.View.X + scale_x(area->X0), s.View.Y + scale_y(y0), 0,
                                   scale_x(area->X1) - scale_x(area->X0), scale_y(y1) - scale_y(y0), 1 };
        nvn.CommandBufferCopyTextureToTexture(&s.Commands, &s.Texture, nullptr, &from, s.Picture, nullptr, &to, NvnCopyFlags_LinearFilter);
    }
    const uint64_t commands = nvn.CommandBufferEndRecording(&s.Commands);
    nvn.QueueSubmitCommands(queue, 1, &commands);
    nvn.QueueFenceSync(queue, &frame.Done, NvnSyncCondition_AllCommands, 0);
    frame.WasUsed = true;
}
