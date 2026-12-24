// plays a game on a pc that draws with a fake nvn, and shows windows in it

#include "nx2-imgui/mod.h"
#include "../../check.h"
#include "imgui.h"
#include "nvn.h"
#include "nx2-imgui/overlay.h"
#include "stack.h"
#include <elf.h>
#include <deque>
#include <functional>
#include <string.h>
#include <string>
#include <switch.h>
#include <vector>

static constexpr u32 Background = 0xFF204060, WindowColor = 0xFF3264C8; // the red byte is the lowest
static constexpr u64 BothSticks = HidNpadButton_StickL | HidNpadButton_StickR;

// ---- nvn. its objects start with a pointer or a number of ours

struct FakeTexture
{
    int              Format, Width, Height;
    std::vector<u64> Pixels;
};

struct FakeCommands
{
    std::vector<std::function<void()>> Recorded;
};

static struct
{
    int     Origin = 1; // upper left
    NvnRect Crop;
    bool    IsSlow; // the gpu only does something when it's waited for
    int     Uploads, Presented;
    NvnDevice* Device;  // of the objects that nvn has
    int     Objects;
    std::deque<std::function<void()>> Work;
} g_Fake;

static void UseDevice(NvnDevice* device, int count)
{
    if (device == nullptr || (g_Fake.Objects > 0 && device != g_Fake.Device))
        Check(false, "all nvn objects have the same device");
    g_Fake.Device = device;
    g_Fake.Objects += count;
}

enum { Sync_Unused, Sync_Waiting, Sync_Done };

static void RunGpu(const NvnSync* until)
{
    while (!g_Fake.Work.empty() && (until == nullptr || until->Data[0] != Sync_Done))
    {
        g_Fake.Work.front()();
        g_Fake.Work.pop_front();
    }
}

template <typename T, typename O> static T*& Get(O* object) { return *(T**)object; }
template <typename T, typename O> static T* Get(const O* object) { return *(T* const*)object; }

static int SizeOfPixel(int format) { return format == NvnFormat_RGBA16F ? 8 : 4; }

static void DeviceFinalize(NvnDevice*) {}
static int DeviceGetWindowOriginMode(const NvnDevice*) { return g_Fake.Origin; }
static void WindowBuilderSetDevice(NvnWindowBuilder*, NvnDevice*) {}
static void WindowBuilderSetTextures(NvnWindowBuilder*, int, const NvnTexture* const*) {}
static u8 WindowInitialize(NvnWindow*, const NvnWindowBuilder*) { return 1; }
static void WindowGetCrop(const NvnWindow*, NvnRect* out) { *out = g_Fake.Crop; }
static void QueuePresentTexture(NvnQueue*, NvnWindow*, int)
{
    g_Fake.Presented++;
    if (!g_Fake.IsSlow)
        RunGpu(nullptr);
}
static void QueueSubmitCommands(NvnQueue*, int, const uint64_t* commands)
{
    for (const auto& command : ((FakeCommands*)commands[0])->Recorded)
        g_Fake.Work.push_back(command);
}
static void QueueFenceSync(NvnQueue*, NvnSync* sync, int, int)
{
    sync->Data[0] = Sync_Waiting;
    g_Fake.Work.push_back([=] { sync->Data[0] = Sync_Done; });
}
static uint8_t SyncInitialize(NvnSync* sync, NvnDevice* device) { sync->Data[0] = Sync_Unused; UseDevice(device, 1); return 1; }
static void SyncFinalize(NvnSync*) { g_Fake.Objects--; }
static int SyncWait(const NvnSync* sync, uint64_t timeout)
{
    // the real one would wait forever
    if (sync->Data[0] == Sync_Unused)
        Check(false, "only waits for work that was sent");
    if (timeout > 0)
        RunGpu(sync);
    return sync->Data[0] == Sync_Done ? 0 : NvnSyncWaitResult_TimedOut;
}
// a builder has the device in its second word
static void MemoryPoolBuilderSetDevice(NvnMemoryPoolBuilder* builder, NvnDevice* device) { ((NvnDevice**)builder)[1] = device; }
static void MemoryPoolBuilderSetDefaults(NvnMemoryPoolBuilder* builder) { *builder = {}; }
static void MemoryPoolBuilderSetFlags(NvnMemoryPoolBuilder*, int) {}
static void MemoryPoolBuilderSetStorage(NvnMemoryPoolBuilder* builder, void* memory, size_t size)
{
    Check((uintptr_t)memory % 0x1000 == 0 && size % 0x1000 == 0, "gives nvn whole pages");
    Get<void>(builder) = memory;
}
static uint8_t MemoryPoolInitialize(NvnMemoryPool* pool, const NvnMemoryPoolBuilder* builder)
{
    UseDevice(((NvnDevice* const*)builder)[1], 1);
    Get<void>(pool) = Get<void>(builder);
    return 1;
}
static void MemoryPoolFinalize(NvnMemoryPool*) { g_Fake.Objects--; }
static uint64_t MemoryPoolGetBufferAddress(const NvnMemoryPool* pool) { return (uint64_t)Get<void>(pool); }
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
static size_t TextureBuilderGetStorageSize(const NvnTextureBuilder* builder)
{
    const FakeTexture* tex = Get<FakeTexture>(builder);
    return (size_t)tex->Width * ((tex->Height + 127) & ~127) * SizeOfPixel(tex->Format);
}
static void TextureBuilderSetStorage(NvnTextureBuilder*, NvnMemoryPool*, ptrdiff_t) {}
static uint8_t TextureInitialize(NvnTexture* tex, const NvnTextureBuilder* builder)
{
    UseDevice(((NvnDevice* const*)builder)[1], 1);
    FakeTexture* fake = Get<FakeTexture>(builder);
    fake->Pixels.assign((size_t)fake->Width * fake->Height, 0xDEADBEEFDEADBEEF);
    Get<FakeTexture>(tex) = fake;
    return 1;
}
static void TextureFinalize(NvnTexture* tex) { delete Get<FakeTexture>(tex); g_Fake.Objects--; }
static int TextureGetWidth(const NvnTexture* tex) { return Get<FakeTexture>(tex)->Width; }
static int TextureGetHeight(const NvnTexture* tex) { return Get<FakeTexture>(tex)->Height; }
static int TextureGetFormat(const NvnTexture* tex) { return Get<FakeTexture>(tex)->Format; }
static uint8_t CommandBufferInitialize(NvnCommandBuffer* commands, NvnDevice* device)
{
    UseDevice(device, 1);
    Get<FakeCommands>(commands) = new FakeCommands;
    return 1;
}
static void CommandBufferFinalize(NvnCommandBuffer* commands) { delete Get<FakeCommands>(commands); g_Fake.Objects--; }
static void CommandBufferAddCommandMemory(NvnCommandBuffer*, const NvnMemoryPool*, ptrdiff_t, size_t) {}
static void CommandBufferAddControlMemory(NvnCommandBuffer*, void*, size_t) {}
static void CommandBufferBeginRecording(NvnCommandBuffer* commands) { Get<FakeCommands>(commands)->Recorded.clear(); }
static uint64_t CommandBufferEndRecording(NvnCommandBuffer* commands) { return (uint64_t)Get<FakeCommands>(commands); }
static void CommandBufferBarrier(NvnCommandBuffer*, int) {}

static bool IsInside(const NvnCopyRegion& region, const FakeTexture* tex)
{
    return region.X >= 0 && region.Y >= 0 && region.Width > 0 && region.Height > 0 && region.X + region.Width <= tex->Width && region.Y + region.Height <= tex->Height;
}

static void CommandBufferCopyBufferToTexture(NvnCommandBuffer* commands, uint64_t address, const NvnTexture* to, const void*, const NvnCopyRegion* region, int)
{
    g_Fake.Uploads++;
    Get<FakeCommands>(commands)->Recorded.push_back([=, tex = Get<FakeTexture>(to), region = *region]
    {
        if (!IsInside(region, tex))
            return Check(false, "uploads are inside of the texture");
        const int size = SizeOfPixel(tex->Format);
        for (int y = 0; y < region.Height; y++)
            for (int x = 0; x < region.Width; x++)
            {
                u64& pixel = tex->Pixels[(size_t)(region.Y + y) * tex->Width + region.X + x];
                pixel = 0;
                memcpy(&pixel, (const char*)address + ((size_t)y * region.Width + x) * size, size);
            }
    });
}

static void CommandBufferCopyTextureToTexture(NvnCommandBuffer* commands, const NvnTexture* from, const void*, const NvnCopyRegion* from_region,
                                              const NvnTexture* to, const void*, const NvnCopyRegion* to_region, int)
{
    Get<FakeCommands>(commands)->Recorded.push_back([=, a = Get<FakeTexture>(from), b = Get<FakeTexture>(to), from = *from_region, to = *to_region]
    {
        if (!IsInside(from, a) || !IsInside(to, b) || a->Format != b->Format)
            return Check(false, "copies fit into both textures");
        for (int y = 0; y < to.Height; y++)
            for (int x = 0; x < to.Width; x++)
                b->Pixels[(size_t)(to.Y + y) * b->Width + to.X + x] =
                    a->Pixels[(size_t)(from.Y + y * from.Height / to.Height) * a->Width + from.X + x * from.Width / to.Width];
    });
}

static void* FindFunction(const char* name)
{
#define FUNCTION(f) if (strcmp(name, "nvn" #f) == 0) return (void*)f
    FUNCTION(DeviceFinalize);
    FUNCTION(DeviceGetWindowOriginMode);
    FUNCTION(WindowBuilderSetDevice);
    FUNCTION(WindowBuilderSetTextures);
    FUNCTION(WindowInitialize);
    FUNCTION(WindowGetCrop);
    FUNCTION(QueuePresentTexture);
    FUNCTION(QueueSubmitCommands);
    FUNCTION(QueueFenceSync);
    FUNCTION(SyncInitialize);
    FUNCTION(SyncFinalize);
    FUNCTION(SyncWait);
    FUNCTION(MemoryPoolBuilderSetDevice);
    FUNCTION(MemoryPoolBuilderSetDefaults);
    FUNCTION(MemoryPoolBuilderSetFlags);
    FUNCTION(MemoryPoolBuilderSetStorage);
    FUNCTION(MemoryPoolInitialize);
    FUNCTION(MemoryPoolFinalize);
    FUNCTION(MemoryPoolGetBufferAddress);
    FUNCTION(TextureBuilderSetDevice);
    FUNCTION(TextureBuilderSetDefaults);
    FUNCTION(TextureBuilderSetTarget);
    FUNCTION(TextureBuilderSetFormat);
    FUNCTION(TextureBuilderSetSize2D);
    FUNCTION(TextureBuilderGetStorageSize);
    FUNCTION(TextureBuilderSetStorage);
    FUNCTION(TextureInitialize);
    FUNCTION(TextureFinalize);
    FUNCTION(TextureGetWidth);
    FUNCTION(TextureGetHeight);
    FUNCTION(TextureGetFormat);
    FUNCTION(CommandBufferInitialize);
    FUNCTION(CommandBufferFinalize);
    FUNCTION(CommandBufferAddCommandMemory);
    FUNCTION(CommandBufferAddControlMemory);
    FUNCTION(CommandBufferBeginRecording);
    FUNCTION(CommandBufferEndRecording);
    FUNCTION(CommandBufferBarrier);
    FUNCTION(CommandBufferCopyBufferToTexture);
    FUNCTION(CommandBufferCopyTextureToTexture);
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

static int g_OperationMode;
static int GetOperationMode() { return g_OperationMode; }
static void Unrelated() {}

u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
void Stack_Call(void (*function)(), void*) { function(); }

// ---- the game's module, as the console's loader leaves it

enum { Import_Bootstrap = 1, Import_Npad, Import_Unrelated, Import_Missing, Import_Own, Import_Late, Import_OperationMode, Import_Count };
static const char* const ImportNames[Import_Count] =
{
    "", "nvnBootstrapLoader", "_ZN2nn3hid13GetNpadStatesEPNS0_16NpadFullKeyStateEiRKj", "_ZN2nn2os10SleepThreadENS_8TimeSpanE",
    "_ZN2nn3hid12GetNpadStateEPNS0_17NpadHandheldStateERKj", "_ZN2nn3hid6detail13GetNpadStatesEPiPNS0_16NpadFullKeyStateEiRKj",
    "_ZN2nn3hid13GetNpadStatesEPNS0_16NpadJoyDualStateEiRKj", "_ZN2nn2oe16GetOperationModeEv",
};

// a module with functions for others. old and new sdks have different tables to find them with
struct Library
{
    alignas(0x1000) struct
    {
        u32 Start, Header;
    } Code;
    alignas(0x1000) struct
    {
        char      Magic[4];
        s32       DynamicOffset;
        Elf64_Sym Symbols[3];
        char      Names[256];
        u32       Hash[16];
        Elf64_Dyn Dynamic[4];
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
        Elf64_Rela Variables[4], Functions[4];
        char       Names[1024];
    } Constants;
    alignas(0x1000) struct
    {
        Elf64_Dyn Dynamic[8];
        void*     Slots[Import_Count];
        u64       Relative;
    } Data;
    alignas(0x1000) char NotAModule[0x1000];
    Library OldLibrary, NewLibrary;
} g_Module;

static u64 OffsetOf(const void* p) { return (const char*)p - (const char*)&g_Module; }

static void BuildLibrary(Library& library, u64 hash_tag, std::initializer_list<u32> hash, const char* const (&names)[2], void* const (&functions)[2])
{
    const auto offset = [&](const void* p) { return (u64)((const char*)p - (const char*)&library); };
    auto& c = library.Constants;
    library.Code.Header = offset(&c);
    memcpy(c.Magic, "MOD0", 4);
    c.DynamicOffset = (s32)(offset(c.Dynamic) - offset(&c));
    size_t name = 1;
    for (int i = 0; i < 2; i++)
    {
        c.Symbols[i + 1] = { .st_name = (u32)name, .st_shndx = 1, .st_value = offset(functions[i]) };
        strcpy(c.Names + name, names[i]);
        name += strlen(names[i]) + 1;
    }
    std::copy(hash.begin(), hash.end(), c.Hash);
    c.Dynamic[0] = { DT_SYMTAB, { offset(c.Symbols) } };
    c.Dynamic[1] = { DT_STRTAB, { offset(c.Names) } };
    c.Dynamic[2] = { (s64)hash_tag, { offset(c.Hash) } };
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
    m.Data.Slots[Import_Own] = &m.Code;
    m.Data.Relative = 0x123;
    // how many lists there are, the number of symbols, then the lists
    BuildLibrary(m.OldLibrary, DT_HASH, { 1, 3, 1, 0, 2, 0 }, { ImportNames[Import_Unrelated], ImportNames[Import_Bootstrap] }, { (void*)Unrelated, (void*)BootstrapLoader });
    // one list that starts at symbol 1, a filter of one word, then the hashes of the names, as `readelf` and the linker have them
    BuildLibrary(m.NewLibrary, DT_GNU_HASH, { 1, 1, 1, 0, 0, 0, 1, 0x1274B242, 0x227F067B },
        { ImportNames[Import_Unrelated], ImportNames[Import_Late] }, { (void*)Unrelated, (void*)GetNpadStates });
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
        { (u64)&g_Module.OldLibrary.Code, 0x1000, MemType_CodeStatic, 0, Perm_Rx },
        { (u64)&g_Module.OldLibrary.Constants, 0x1000, MemType_CodeStatic, 0, Perm_R },
        { (u64)&g_Module.NewLibrary.Code, 0x1000, MemType_CodeStatic, 0, Perm_Rx },
        { (u64)&g_Module.NewLibrary.Constants, 0x1000, MemType_CodeStatic, 0, Perm_R },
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

static void MakeWindow(int width, int height, int format, NvnRect crop = {})
{
    auto& g = g_Game;
    const NvnTexture* textures[3];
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
    g.Pictures[index].Pixels.assign(g.Pictures[index].Pixels.size(), Background);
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

static bool g_HasSecondWindow, g_HasText, g_OpenText;
static char g_Text[8];
static int g_Clicks, g_Huds, g_Opens;

static void DrawMenu()
{
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(200, 100, 50, 255));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::SetNextWindowPos(ImVec2(320, 180));
    ImGui::SetNextWindowSize(ImVec2(400, 200));
    ImGui::Begin("menu", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize);
    if (ImGui::Button("button"))
        g_Clicks++;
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
    MakeWindow(1920, 1080, NvnFormat_BGRA8);
    CheckWindow(PlayFrame(), hud, 0xFFC86432, "hud after the game made new pictures");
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

int main()
{
    BuildModule();
    Overlay_SetHudShown(false);
    Check(R_SUCCEEDED(Overlay_Run({ .DrawMenu = DrawMenu, .DrawHud = DrawHud, .OpenMenu = [] { g_Opens++; } })) && Mod_GetLog()[0] == 0, "finds the game's links");
    Check(g_Module.Data.Slots[Import_Unrelated] == (void*)Unrelated && g_Module.Data.Slots[Import_Missing] == nullptr && g_Module.Data.Relative == 0x123,
          "leaves other links alone");
    Check(g_Module.Data.Slots[Import_Own] == &g_Module.Code, "and those of the module that reads the controllers");

    StartGame();
    MakeWindow(1920, 1080, NvnFormat_RGBA8);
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

    // the game shows less of its picture to be faster, while the gpu still has an upload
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
    CheckWindow(PlayFrames(3), { 480, 1080 - 270 - 300, 600, 300 }, WindowColor, "upside down");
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

    MakeWindow(1920, 1080, 0x7FFF);
    PressSticks();
    Check(strstr(Mod_GetLog(), "format") != nullptr, "says that it can't draw into the game's picture");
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
    Check(g_Game.HasController, "the game always sees which controllers are connected");
    return CheckResult();
}
