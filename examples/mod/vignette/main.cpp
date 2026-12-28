// darkens the edges of the game's picture with a shader of its own. shaders.h has the .glsl files, compiled with make shaders.
// all nvn calls for it are here, so a mod without imgui can do the same

#include "../../../backends/nvn.h"
#include "../../../src/mod/stack.h"
#include "imgui.h"
#include "nx2-imgui/links.h"
#include "nx2-imgui/nvn_shader.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include "shaders.h"
#include <algorithm>
#include <string.h>

static constexpr int FrameCount = 4; // that the gpu can be behind. a window can't have more pictures

// the same as in vignette_fsh.glsl
struct Settings
{
    float Strength = 0.8f, Start = 0.4f;
};

// what the gpu can reach
struct alignas(0x1000) Memory
{
    // first, as nvn can't have shaders at the end of its memory
    alignas(0x100) char     VertexShader[sizeof(vignette_vsh_dksh)];
    alignas(0x100) char     FragmentShader[sizeof(vignette_fsh_dksh)];
    alignas(0x100) uint16_t Indices[3];
    struct
    {
        alignas(0x100) Settings Uniforms;
        alignas(0x100) char     Commands[0x10000];
    } Frames[FrameCount];
};

static Memory g_Memory;
alignas(0x1000) static char g_QueueMemory[0x200000];
alignas(16) static char g_Control[FrameCount][0x1000];
alignas(16) static char g_Stack[0x10000];

static struct
{
    NvnFunctions      Nvn;
    NvnDevice*        Device;
    bool              IsReady;
    const char*       Error;
    int               Frame;

    NvnMemoryPool     Pool;
    NvnQueue          Queue; // the game's stays as it is, nvn can't tell what is set in it
    NvnSync           GameDone, Done[FrameCount];
    NvnCommandBuffer  Commands;
    NvnProgram        Program;

    NvnPolygonState      Polygon;
    NvnColorState        Color;
    NvnChannelMaskState  ChannelMask;
    NvnDepthStencilState DepthStencil;
    NvnBlendState        Blend;
    NvnMultisampleState  Multisample;
} g_State;

static bool     g_IsShown = true;
static Settings g_Settings;

static uint64_t AddressOf(const void* p) { return g_State.Nvn.MemoryPoolGetBufferAddress(&g_State.Pool) + ((const char*)p - (const char*)&g_Memory); }

static const char* MakeProgram()
{
    auto& s = g_State;
    NvnShaderControl vertex, fragment;
    if (const char* error = LoadNvnShader(&vertex, g_Memory.VertexShader, vignette_vsh_dksh))
        return error;
    if (const char* error = LoadNvnShader(&fragment, g_Memory.FragmentShader, vignette_fsh_dksh))
        return error;
    const NvnShader shaders[] = { { AddressOf(g_Memory.VertexShader), &vertex }, { AddressOf(g_Memory.FragmentShader), &fragment } };
    if (!s.Nvn.ProgramInitialize(&s.Program, s.Device) || !s.Nvn.ProgramSetShaders(&s.Program, 2, shaders))
        return "nvn can't use the shaders";
    return nullptr;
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
}

// returns what went wrong, or null
static const char* Start(NvnDevice* device, NvnGetProcAddress get_function)
{
    auto& s = g_State;
    NvnFunctions& nvn = s.Nvn;
    s.Device = device;
#define LOAD(type, name, arguments) \
    if ((nvn.name = (type (*) arguments)get_function(s.Device, "nvn" #name)) == nullptr) \
        return "the game's nvn doesn't have nvn" #name;
    NVN_FUNCTIONS(LOAD)
#undef LOAD

    NvnMemoryPoolBuilder memory;
    nvn.MemoryPoolBuilderSetDefaults(&memory); // also forgets the device
    nvn.MemoryPoolBuilderSetDevice(&memory, s.Device);
    nvn.MemoryPoolBuilderSetFlags(&memory, NvnMemoryPoolFlags_CpuUncached | NvnMemoryPoolFlags_GpuCached | NvnMemoryPoolFlags_ShaderCode);
    nvn.MemoryPoolBuilderSetStorage(&memory, &g_Memory, sizeof(g_Memory));
    if (!nvn.MemoryPoolInitialize(&s.Pool, &memory))
        return "nvn can't use our memory";

    NvnQueueBuilder queue;
    nvn.QueueBuilderSetDefaults(&queue);
    nvn.QueueBuilderSetDevice(&queue, s.Device);
    nvn.QueueBuilderSetFlags(&queue, NvnQueueFlags_NoInterlock | NvnQueueFlags_NoZcull); // needs less memory
    const size_t queue_size = nvn.QueueBuilderGetQueueMemorySize(&queue);
    if (queue_size > sizeof(g_QueueMemory))
        return "our queue needs more memory than expected";
    nvn.QueueBuilderSetQueueMemory(&queue, g_QueueMemory, queue_size);
    if (!nvn.QueueInitialize(&s.Queue, &queue))
        return "nvn can't make a queue";

    bool has_syncs = nvn.SyncInitialize(&s.GameDone, s.Device);
    for (NvnSync& done : s.Done)
        has_syncs &= nvn.SyncInitialize(&done, s.Device);
    if (!has_syncs || !nvn.CommandBufferInitialize(&s.Commands, s.Device))
        return "nvn can't make a command buffer";
    if (const char* error = MakeProgram())
        return error;
    SetStates();
    for (uint16_t i = 0; i < 3; i++)
        g_Memory.Indices[i] = i;
    s.Frame = 0;
    s.IsReady = true;
    return nullptr;
}

static void Stop()
{
    auto& s = g_State;
    if (s.IsReady)
    {
        s.Nvn.QueueFinalize(&s.Queue); // waits for the gpu
        s.Nvn.ProgramFinalize(&s.Program);
        s.Nvn.CommandBufferFinalize(&s.Commands);
        s.Nvn.SyncFinalize(&s.GameDone);
        for (NvnSync& done : s.Done)
            s.Nvn.SyncFinalize(&done);
        s.Nvn.MemoryPoolFinalize(&s.Pool);
    }
    s.IsReady = false;
}

static uint64_t Record(const NvnWindow* window, const NvnTexture* picture, int index)
{
    auto& s = g_State;
    const NvnFunctions& nvn = s.Nvn;
    auto& frame = g_Memory.Frames[index];
    frame.Uniforms = g_Settings;
    // the part of the picture that is shown
    NvnRect view;
    nvn.WindowGetCrop(window, &view);
    if (view.Width == 0)
        view = { 0, 0, nvn.TextureGetWidth(picture), nvn.TextureGetHeight(picture) };

    nvn.CommandBufferAddCommandMemory(&s.Commands, &s.Pool, frame.Commands - (char*)&g_Memory, sizeof(frame.Commands));
    nvn.CommandBufferAddControlMemory(&s.Commands, g_Control[index], sizeof(g_Control[index]));
    nvn.CommandBufferBeginRecording(&s.Commands);
    // the cpu changed the settings
    nvn.CommandBufferBarrier(&s.Commands, NvnBarrier_OrderPrimitives | NvnBarrier_InvalidateShader);
    nvn.CommandBufferSetRenderTargets(&s.Commands, 1, &picture, nullptr, nullptr, nullptr);
    nvn.CommandBufferSetViewport(&s.Commands, view.X, view.Y, view.Width, view.Height);
    nvn.CommandBufferSetScissor(&s.Commands, view.X, view.Y, view.Width, view.Height);
    nvn.CommandBufferBindProgram(&s.Commands, &s.Program, NvnStageBits_Graphics);
    nvn.CommandBufferBindPolygonState(&s.Commands, &s.Polygon);
    nvn.CommandBufferBindColorState(&s.Commands, &s.Color);
    nvn.CommandBufferBindChannelMaskState(&s.Commands, &s.ChannelMask);
    nvn.CommandBufferBindDepthStencilState(&s.Commands, &s.DepthStencil);
    nvn.CommandBufferBindBlendState(&s.Commands, &s.Blend);
    nvn.CommandBufferBindMultisampleState(&s.Commands, &s.Multisample);
    nvn.CommandBufferBindUniformBuffer(&s.Commands, NvnStage_Fragment, 0, AddressOf(&frame.Uniforms), 0x100);
    // the shader has the corners
    nvn.CommandBufferDrawElementsBaseVertex(&s.Commands, NvnPrimitive_Triangles, NvnIndexType_16Bit, 3, AddressOf(g_Memory.Indices), 0);
    return nvn.CommandBufferEndRecording(&s.Commands);
}

static const char* Draw(NvnQueue* game_queue, const NvnWindow* window, const NvnTexture* picture)
{
    auto& s = g_State;
    const NvnFunctions& nvn = s.Nvn;
    const int index = s.Frame % FrameCount;
    NvnSync* done = &s.Done[index];
    // the game can't be that far ahead, so this doesn't take long
    if (s.Frame >= FrameCount)
        nvn.SyncWait(done, UINT64_MAX);
    const uint64_t commands = Record(window, picture, index);
    // after what the game drew, and before it shows that
    nvn.QueueFenceSync(game_queue, &s.GameDone, NvnSyncCondition_AllCommands, 0);
    nvn.QueueFlush(game_queue);
    nvn.QueueWaitSync(&s.Queue, &s.GameDone);
    nvn.QueueSubmitCommands(&s.Queue, 1, &commands);
    nvn.QueueFenceSync(&s.Queue, done, NvnSyncCondition_AllCommands, 0);
    nvn.QueueFlush(&s.Queue);
    // if the gpu can't draw this, the game would wait for it forever
    if (s.Frame++ == 0)
    {
        NvnQueueError error;
        if (nvn.SyncWait(done, 1000000000) >= NvnSyncWaitResult_TimedOut || nvn.QueueGetError(&s.Queue, &error) != 0)
        {
            s.IsReady = false; // nvn would also wait for it forever in Stop
            return "the gpu can't run the shaders";
        }
    }
    nvn.QueueWaitSync(game_queue, done);
    return nullptr;
}

// ---- the game's nvn. without Overlay_Run, a mod needs the same

static struct
{
    NvnGetProcAddress GetProcAddress;
    void (*DeviceFinalize)(NvnDevice*);
    void (*WindowBuilderSetDevice)(NvnWindowBuilder*, NvnDevice*);
    void (*WindowBuilderSetTextures)(NvnWindowBuilder*, int count, const NvnTexture* const* textures);
    void (*QueuePresentTexture)(NvnQueue*, NvnWindow*, int index);
    uint8_t (*WindowInitialize)(NvnWindow*, const NvnWindowBuilder*);
} g_Game;

// games can have more than one
struct GameWindow
{
    const void*       Id; // nvn's window or builder
    NvnDevice*        Device;
    const NvnTexture* Pictures[FrameCount];
};
static GameWindow g_Builder; // the last one
static GameWindow g_Windows[8];
static int        g_NextWindow;

static GameWindow& GetBuilder(const NvnWindowBuilder* builder)
{
    if (g_Builder.Id != builder)
        g_Builder = { builder };
    return g_Builder;
}

static GameWindow* FindWindow(const NvnWindow* window)
{
    for (GameWindow& known : g_Windows)
        if (known.Id == window)
            return &known;
    return nullptr;
}

static void OnDeviceFinalize(NvnDevice* device)
{
    if (device == g_State.Device)
        Stop();
    g_Game.DeviceFinalize(device);
}

static void OnWindowBuilderSetDevice(NvnWindowBuilder* builder, NvnDevice* device)
{
    GetBuilder(builder).Device = device;
    g_Game.WindowBuilderSetDevice(builder, device);
}

static void OnWindowBuilderSetTextures(NvnWindowBuilder* builder, int count, const NvnTexture* const* textures)
{
    std::copy_n(textures, std::min(count, FrameCount), GetBuilder(builder).Pictures);
    g_Game.WindowBuilderSetTextures(builder, count, textures);
}

static uint8_t OnWindowInitialize(NvnWindow* window, const NvnWindowBuilder* builder)
{
    GameWindow* known = FindWindow(window);
    // the oldest is long gone
    if (known == nullptr)
        known = &g_Windows[g_NextWindow++ % IM_COUNTOF(g_Windows)];
    *known = GetBuilder(builder);
    known->Id = window;
    return g_Game.WindowInitialize(window, builder);
}

static void OnQueuePresentTexture(NvnQueue* queue, NvnWindow* window, int index)
{
    auto& s = g_State;
    static const GameWindow* known;
    known = FindWindow(window);
    if (g_IsShown && s.Error == nullptr && known != nullptr && known->Device != nullptr && known->Pictures[index] != nullptr)
    {
        // games can use another device after a video
        if (known->Device != s.Device)
            Stop();
        // the game's threads can have a small stack
        if (!s.IsReady)
            Stack_Call([] { g_State.Error = Start(known->Device, g_Game.GetProcAddress); }, g_Stack + sizeof(g_Stack));
        if (s.Error == nullptr)
            s.Error = Draw(queue, window, known->Pictures[index]);
    }
    g_Game.QueuePresentTexture(queue, window, index);
}

static void* OnGetProcAddress(const NvnDevice* device, const char* name);

// the game gets ours instead of these
static void* Replace(const char* name, void* function)
{
    const struct { const char* Name; void** Original; void* Replacement; } replacements[] =
    {
        { "nvnDeviceGetProcAddress", (void**)&g_Game.GetProcAddress, (void*)OnGetProcAddress },
        { "nvnDeviceFinalize", (void**)&g_Game.DeviceFinalize, (void*)OnDeviceFinalize },
        { "nvnWindowBuilderSetDevice", (void**)&g_Game.WindowBuilderSetDevice, (void*)OnWindowBuilderSetDevice },
        { "nvnWindowBuilderSetTextures", (void**)&g_Game.WindowBuilderSetTextures, (void*)OnWindowBuilderSetTextures },
        { "nvnWindowInitialize", (void**)&g_Game.WindowInitialize, (void*)OnWindowInitialize },
        { "nvnQueuePresentTexture", (void**)&g_Game.QueuePresentTexture, (void*)OnQueuePresentTexture },
    };
    for (const auto& r : replacements)
        if (function != nullptr && strcmp(name, r.Name) == 0)
        {
            *r.Original = function;
            return r.Replacement;
        }
    return function;
}

static void* OnGetProcAddress(const NvnDevice* device, const char* name) { return Replace(name, g_Game.GetProcAddress(device, name)); }

static void* OnBootstrapLoader(const char* name);
static Link g_BootstrapLoader = { "nvnBootstrapLoader", (void*)OnBootstrapLoader };

static void* OnBootstrapLoader(const char* name) { return Replace(name, ((decltype(OnBootstrapLoader)*)g_BootstrapLoader.Original)(name)); }

// ----

static void DrawMenu()
{
    ImGui::SetNextWindowPos(ImVec2(40, 40), ImGuiCond_Once);
    Theme::BeginWindow("Vignette");
    static constexpr float width = 440;
    Theme::Settings rows(width);
    rows.Switch("Darken the edges", &g_IsShown);
    rows.Slider("Strength", &g_Settings.Strength, 0, 1, "%.2f");
    rows.Slider("Clear area", &g_Settings.Start, 0, 1, "%.2f");
    if (g_State.Error != nullptr)
    {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
        Theme::TextColored(Theme::ErrorColor, "This doesn't work here: %s", g_State.Error);
        ImGui::PopTextWrapPos();
    }
    Theme::EndWindow();
}

int main()
{
    const Result rc = Overlay_Run({ .OnDrawMenu = DrawMenu });
    // after Overlay_Run, so that this draws first, below the windows
    Links_Replace(&g_BootstrapLoader, 1, true);
    return rc;
}
