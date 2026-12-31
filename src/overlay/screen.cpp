// plugins can't use the applet service, so this asks the display service directly.
// libounce's vi2.c has some of the commands

#include "screen.h"
#include "../common/clock.h"
#include "../plugin/log.h"
#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <malloc.h>
#include <math.h>
#include <string.h>
#include <switch2/services/vi2.h>

struct ImageDesc
{
    u32 Type;
    u16 LastX, LastY;
    u32 Offset;
    u32 Size;
    u64 Reserved0;
    u8  Kind, Components, SampleFormat, Swizzle;
    u32 Reserved1;
    u32 Pitch;       // in gobs
    u32 BlockHeight; // 1 << this gobs
    u8  Reserved2[0x58];
};
static_assert(sizeof(ImageDesc) == 0x80);

struct RegisterImagesIn
{
    u32       Slot;
    u32       FirstId;
    ImageDesc Desc;
    u32       Flags;
    u32       Count;
    u64       First, Last;
    u32       Memory;
    u64       Reserved;
} NX_PACKED;
static_assert(sizeof(RegisterImagesIn) == 0xAC);

struct PresentIn
{
    u64               Layer;
    u32               Slot;
    u32               ImageId;
    Vi2PresentOptions Options;
    Vi2Dependency     Producer; // nothing to wait for, the cpu is done
};
static_assert(sizeof(PresentIn) == 0x60);

struct RetireIn
{
    u64               Layer;
    u32               Slot;
    Vi2PresentOptions Options;
} NX_PACKED;
static_assert(sizeof(RetireIn) == 0x4C);

struct PresentOut
{
    u64           FreeSlots;
    Vi2Dependency Release;
};

struct Step
{
    const char* Name;
    Result    (*Open)();
    void      (*Close)();
};

// ids are ours to choose
static constexpr u64 ClientId = 0x4D49584E; // NXIM
static constexpr u64 LayerId = ClientId;
static constexpr u64 NobodyId = ClientId - 1; // a screen that is routed to it shows nothing
static constexpr int MaxSessions = 16;
static constexpr Result NameTaken = MAKERESULT(114, 9);
static constexpr u32 FirstImageId = 1;
static constexpr u64 ProcessClient = 1; // the client id is a process id or our own
enum : u32 { Notification_Display = 1, Notification_LayerDestroyed, Notification_LayerFree };

// what the route puts on top of each other. each one shows what its program draws for that screen: games draw for the
// lowest one, the console's own ui is on the middle one, and nobody but overlays uses the top one
struct Route
{
    const char* Screen;
    u64         Pid;
    Result      Error;
};
static Route g_Behind = { "screen0" }, g_Console = { "screen1" };
static constexpr char TopScreen[] = "screen2", TopDisplay[] = "overlay0";

static TipcService g_ManagerRoot, g_Manager, g_Session, g_RouterRoot, g_Router;
static Handle      g_Event;
static u64         g_SessionId;
static u32         g_Slot, g_Memory;
static u8*         g_Images; // the pixels in the order the display wants
static ScreenStrip g_Strips[ScreenStripCount]; // their pixels are behind the images
static int         g_Index, g_OpenSteps;
static bool        g_Shown, g_WasShown; // now, and since it was opened
static bool        g_Asks120Hz;

static constexpr u64 DisplayWaitNs = 50000000; // some pictures at 60 hz
static constexpr u64 DisplayPollNs = 1000000;
static constexpr u64 PictureNs = 17000000;     // nothing tells when the display is done with a change, so wait for some

// the display only turns pictures in handheld that are made of blocks, like those of games.
// a block is a column of gobs, which have 16x8 pixels. see cpu_window.c in libounce
static constexpr int GobWidth = 16, GobHeight = 8, GobSize = 512;
static constexpr int BlockHeight = 4, BlockGobs = 1 << BlockHeight;

static constexpr int PitchInGobs = ScreenWidth / GobWidth;
static constexpr int BlockRows = (ScreenHeight + GobHeight * BlockGobs - 1) / (GobHeight * BlockGobs);
static constexpr size_t ImageSize = (size_t)PitchInGobs * BlockRows * BlockGobs * GobSize;
static_assert(ScreenWidth % GobWidth == 0 && ScreenHeight % GobHeight == 0 && ScreenStripHeight % GobHeight == 0);

static constexpr u64 Name(const char* name)
{
    u64 packed = 0;
    for (int i = 0; i < 8 && name[i] != 0; i++)
        packed |= (u64)name[i] << i * 8;
    return packed;
}

template <typename... T>
static Result Send(TipcService& service, u32 command, T... args)
{
    u8 in[(sizeof(T) + ... + 0)];
    size_t size = 0;
    ((memcpy(in + size, &args, sizeof(T)), size += sizeof(T)), ...);
    return tipcDispatchIn(&service, command, in);
}

static Result OpenService(const char* name, u32 interface, TipcService* root, TipcService* out)
{
    Handle handle;
    Result rc = smGetServiceOriginal(&handle, smEncodeName(name));
    if (R_FAILED(rc))
        return rc;
    tipcCreate(root, handle);
    rc = tipcDispatchIn(root, 1, interface, .out_num_objects = 1, .out_objects = out);
    if (R_FAILED(rc))
        tipcClose(root);
    return rc;
}

static void CloseService(TipcService* root, TipcService* service)
{
    tipcClose(service);
    tipcClose(root);
}

static Result OpenManager() { return OpenService("vi2:v", 7, &g_ManagerRoot, &g_Manager); }
static void CloseManager() { CloseService(&g_ManagerRoot, &g_Manager); }

static void CloseProcess() { Send(g_Manager, 322, ClientId); }
static Result OpenProcess()
{
    const struct { u64 Id; u32 Mode; } NX_PACKED in = { ClientId, 0 };
    CloseProcess(); // in case the plugin crashed before
    return tipcDispatchIn(&g_Manager, 321, in, .in_num_handles = 1, .in_handles = { CUR_PROCESS_HANDLE });
}

static Result OpenSession()
{
    // if the display didn't let go of an old layer, its id stays taken until the console restarts
    for (int i = 0;; i++)
    {
        g_SessionId = ClientId + i;
        const struct { u64 Id, Flags; } in = { g_SessionId, 0 };
        const Result rc = tipcDispatchInOut(&g_Manager, 101, in, g_Slot, .out_num_objects = 1, .out_objects = &g_Session);
        if (R_SUCCEEDED(rc) && i > 0)
            Overlay_Log("the display still has %d old layers", i);
        if (rc != NameTaken || i == MaxSessions - 1)
            return rc;
    }
}
static void CloseSession()
{
    Send(g_Manager, 102, g_Slot);
    tipcClose(&g_Session);
}

static constexpr size_t ImagesSize = ImageSize * ScreenBufferCount, StripSize = (size_t)ScreenWidth * (ScreenStripHeight + ScreenLayerHeight) * sizeof(u32);

Result Screen_Init()
{
    g_Images = (u8*)memalign(0x10000, ImagesSize + ScreenStripCount * StripSize);
    if (g_Images == nullptr)
        return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    for (int i = 0; i < ScreenStripCount; i++)
    {
        g_Strips[i].Pixels = (u32*)(g_Images + ImagesSize + i * StripSize);
        g_Strips[i].Layer = g_Strips[i].Pixels + (size_t)ScreenWidth * ScreenStripHeight;
    }
    return 0;
}

static Result OpenMemory()
{
    memset(g_Images, 0, ImagesSize);
    armDCacheFlush(g_Images, ImagesSize);
    const struct { u64 Id, Address, Size; } in = { ClientId, (u64)g_Images, ImagesSize };
    return tipcDispatchInOut(&g_Manager, 323, in, g_Memory);
}
static void CloseMemory() { Send(g_Manager, 324, ClientId, g_Memory); }

static Result OpenImages()
{
    RegisterImagesIn in = {};
    in.Slot = g_Slot;
    in.FirstId = FirstImageId;
    in.Desc.Type = 0x402;
    in.Desc.LastX = ScreenWidth - 1;
    in.Desc.LastY = ScreenHeight - 1;
    in.Desc.Size = ImageSize;
    in.Desc.Kind = 8; // blocks. 9 has another order inside of a gob
    in.Desc.Components = 6;
    in.Desc.SampleFormat = 3;
    in.Desc.Swizzle = 0xE4; // rgba
    in.Desc.Pitch = PitchInGobs;
    in.Desc.BlockHeight = BlockHeight;
    in.Count = ScreenBufferCount;
    in.First = (u64)g_Memory << 32;
    in.Last = in.First + ImageSize * ScreenBufferCount - 1;
    in.Memory = g_Memory;
    return tipcDispatchIn(&g_Manager, 241, in);
}

static Result OpenEvent()
{
    u32 limit = 0;
    const Result rc = tipcDispatchOut(&g_Session, 1, limit);
    if (R_FAILED(rc))
        return rc;
    limit = limit < 0x3FF ? limit : 0x3FF;
    return tipcDispatchIn(&g_Session, 11, limit, .out_handle_attrs = { SfOutHandleAttr_HipcMove }, .out_handles = &g_Event);
}
static void CloseEvent() { svcCloseHandle(g_Event); }

static bool WaitForNotification(u32 index)
{
    const u64 deadline = NowNs() + DisplayWaitNs;
    for (u64 now; (now = NowNs()) < deadline;)
    {
        if (R_FAILED(svcWaitSynchronizationSingle(g_Event, deadline - now)))
            return false;
        // before they are read, or one that comes in between is lost
        (void)svcClearEvent(g_Event);
        u32 bits[32] = {};
        if (R_FAILED(tipcDispatch(&g_Session, 21, .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out }, .buffers = { { bits, sizeof(bits) } })))
            return false;
        if (bits[index / 32] >> index % 32 & 1)
            return true;
    }
    return false;
}

static Result SetRoute(const char* screen, u64 client) { return Send(g_Router, 521, Name(screen), ProcessClient, client); }

static Result OpenRouter() { return OpenService("vi2:m2", 0x8001, &g_RouterRoot, &g_Router); }
static void CloseRouter() { CloseService(&g_RouterRoot, &g_Router); }

static Result TakeTopScreen() { return SetRoute(TopScreen, g_SessionId); }
static void LeaveTopScreen()
{
    (void)SetRoute(TopScreen, NobodyId);
    if (g_Shown)
    {
        svcSleepThread(PictureNs);
        Screen_Hide();
        svcSleepThread(2 * PictureNs);
    }
}

static Result OpenDisplay() { return Send(g_Session, 101, Name(TopDisplay), Notification_Display); }
static void CloseDisplay()
{
    Screen_Ask120Hz(false);
    if (R_SUCCEEDED(Send(g_Session, 102, Name(TopDisplay))) && !WaitForNotification(Notification_Display))
        Overlay_Log("the display didn't confirm that it's closed");
}
static Result OpenLayer() { return Send(g_Session, 201, LayerId, Notification_LayerDestroyed, Notification_LayerFree); }
static void CloseLayer()
{
    if (R_SUCCEEDED(Send(g_Session, 202, LayerId)) && !WaitForNotification(Notification_LayerDestroyed))
        Overlay_Log("the display didn't confirm that the layer is gone");
}
static Result AttachLayer() { return Send(g_Session, 251, LayerId, Name(TopDisplay)); }
static void DetachLayer()
{
    Send(g_Session, 252, LayerId);
    // only works once it's detached
    Send(g_Session, 112, Name(TopDisplay), Name("default"));
    if (g_Shown)
        svcSleepThread(PictureNs);
}
static Result SelectLayer() { return Send(g_Session, 111, Name(TopDisplay), Name("default"), LayerId); }

// they are closed in the opposite order. the top screen only lets go of a layer that was detached while it was shown,
// so the route comes between them
static constexpr Step Steps[] =
{
    { "open the display manager", OpenManager, CloseManager },
    { "register the process",     OpenProcess, CloseProcess },
    { "open a session",           OpenSession, CloseSession },
    { "share the memory",         OpenMemory,  CloseMemory },
    { "register the images",      OpenImages,  nullptr },
    { "get the event",            OpenEvent,   CloseEvent },
    { "open the display",         OpenDisplay, CloseDisplay },
    { "create the layer",         OpenLayer,   CloseLayer },
    { "open the router",          OpenRouter,  CloseRouter },
    { "take the top screen",      TakeTopScreen, LeaveTopScreen },
    { "attach the layer",         AttachLayer, DetachLayer },
    { "select the layer",         SelectLayer, nullptr },
};

Result Screen_Open()
{
    g_Index = 0;
    g_Shown = g_WasShown = g_Asks120Hz = false;
    g_Behind.Pid = g_Console.Pid = 0;
    for (const Step& step : Steps)
    {
        const Result rc = step.Open();
        if (R_FAILED(rc))
        {
            Overlay_Log("can't %s: 0x%x", step.Name, rc);
            Screen_Close(0, 0);
            return rc;
        }
        g_OpenSteps++;
    }
    return 0;
}

bool Screen_GetBuffer(ScreenBuffer* out)
{
    *out = { g_Strips, g_Index };
    u64 free_slots = 0;
    // without an answer, draw anyway
    return R_FAILED(tipcDispatchInOut(&g_Session, 212, LayerId, free_slots)) || (free_slots >> g_Index & 1) != 0;
}

// the display adds the color as it is to what alpha leaves of the game, and it does that with linear light. everyone
// else mixes the values themselves. this looks the same as that on a dark and on a white game
static constexpr float Gamma = 2.2f;

// powf is far too slow for all pixels of a menu that fades
struct LightTables
{
    static constexpr int Size = 512;
    float Light[Size + 2], Value[Size + 2]; // the second one by the square root of the light, or dark colors would be off

    LightTables()
    {
        for (int i = 0; i < Size + 2; i++)
        {
            Light[i] = powf((float)i / Size, Gamma);
            Value[i] = 255 * powf((float)i / Size, 2 / Gamma);
        }
    }
    static float Find(const float* table, float v) // from 0 to 1
    {
        const float at = v * Size;
        const int i = (int)at;
        return table[i] + (table[i + 1] - table[i]) * (at - i);
    }
};
static const LightTables g_Tables;

static float ToLight(float value) { return LightTables::Find(g_Tables.Light, value / 255); }
static float FromLight(float light) { return LightTables::Find(g_Tables.Value, sqrtf(light)); }

static u32 ToDisplay(ScreenStrip& strip, u32 pixel)
{
    static constexpr float Dark = 38;
    const u32 alpha = pixel >> 24;
    if (alpha == 0)
        return 0; // any color would still be added
    if (alpha == 255)
        return pixel;
    auto& result = strip.Known[pixel * 0x9E3779B1u >> 22];
    if (result.In == pixel)
        return result.Out;
    const float solid = alpha / 255.0f, dark = ToLight(Dark);
    float on_dark[3];
    for (int i = 0; i < 3; i++)
        on_dark[i] = (pixel >> i * 8 & 0xFF) * solid + Dark * (1 - solid);
    const float average = (on_dark[0] + on_dark[1] + on_dark[2]) / 3, on_white = average + (255 - Dark) * (1 - solid);
    const u32 out_alpha = (u32)ceilf((1 - (ToLight(on_white) - ToLight(average)) / (1 - dark)) * 255);
    const float behind = dark * (1 - out_alpha / 255.0f);
    u32 out = out_alpha << 24;
    for (int i = 0; i < 3; i++)
    {
        const float light = std::max(ToLight(on_dark[i]) - behind, 0.0f);
        out |= (u32)(FromLight(light) + 0.5f) << i * 8;
    }
    result = { pixel, out };
    return out;
}

static void CopyGob(ScreenStrip& strip, u8* gob, const u32* pixels)
{
    u32 last = 0, last_out = 0; // while a menu fades, most pixels are like the one before
    // 4 pixels at a time, in groups of 4 rows
    for (int i = 0; i < GobSize / 16; i++)
    {
        u32 group[4];
        memcpy(group, pixels + ((i >> 3 & 1) * 4 + (i & 3)) * ScreenWidth + ((i >> 4) * 2 + (i >> 2 & 1)) * 4, 16);
        // most are solid or empty
        if ((group[0] & group[1] & group[2] & group[3]) >> 24 != 255 && (group[0] | group[1] | group[2] | group[3]) != 0)
            for (u32& pixel : group)
            {
                if (pixel != last)
                {
                    last = pixel;
                    last_out = ToDisplay(strip, pixel);
                }
                pixel = last_out;
            }
        memcpy(gob + i * 16, group, 16);
    }
}

void Screen_Copy(ScreenStrip& strip, int x0, int y0, int x1, int y1)
{
    u8* image = g_Images + g_Index * ImageSize;
    for (int y = y0, end; y < y1; y = end)
    {
        const int row = y / GobHeight, block_row = row / BlockGobs;
        end = std::min(y1, (block_row + 1) * BlockGobs * GobHeight);
        for (int x = x0; x < x1; x += GobWidth)
        {
            const int block = block_row * PitchInGobs + x / GobWidth;
            u8* first = image + (size_t)(block * BlockGobs + row % BlockGobs) * GobSize;
            u8* gob = first;
            for (int gob_y = y; gob_y < end; gob_y += GobHeight, gob += GobSize)
                CopyGob(strip, gob, strip.Pixels + (size_t)(gob_y % ScreenStripHeight) * ScreenWidth + x);
            // each flush waits until it's done, so do it once for all that are next to each other
            armDCacheFlush(first, gob - first);
        }
    }
}

Result Screen_Present()
{
    PresentIn in = {};
    in.Layer = LayerId;
    in.Slot = g_Index;
    in.ImageId = FirstImageId + g_Index;
    vi2MakeBasicPresentOptions(&in.Options, ScreenWidth, ScreenHeight, armGetSystemTick());
    PresentOut out;
    const Result rc = tipcDispatchInOut(&g_Session, 229, in, out);
    g_Index = (g_Index + 1) % ScreenBufferCount;
    return rc;
}

void Screen_Ask120Hz(bool ask)
{
    static constexpr u64 rate_120hz = 1 << 1;
    if (ask == g_Asks120Hz)
        return;
    g_Asks120Hz = ask; // also if it fails, or it would be in the log for each frame
    if (const Result rc = Send(g_Session, 301, Name(TopDisplay), ask ? rate_120hz : 0, rate_120hz); R_FAILED(rc))
        Overlay_Log("can't request %s hz: 0x%x", ask ? "120" : "60", rc);
}

static Result SetShown(bool shown)
{
    const Result rc = Send(g_Router, 526, shown ? 2u : 1u);
    if (R_SUCCEEDED(rc))
        g_Shown = shown;
    g_WasShown |= g_Shown;
    return rc;
}

static void RouteProgram(Route& route, u64 pid)
{
    if (pid == 0 || pid == route.Pid)
        return;
    // fails while the program starts
    const Result rc = SetRoute(route.Screen, pid);
    if (R_SUCCEEDED(rc))
        route.Pid = pid;
    else if (rc != route.Error)
        Overlay_Log("can't show program %lu on %s behind the overlay: 0x%x", pid, route.Screen, rc);
    route.Error = rc;
}

Result Screen_Show(u64 behind_pid, u64 console_pid)
{
    RouteProgram(g_Behind, behind_pid);
    RouteProgram(g_Console, console_pid);
    return g_Shown ? 0 : SetShown(true);
}

void Screen_Hide()
{
    if (g_Shown)
        if (const Result rc = SetShown(false); R_FAILED(rc))
            Overlay_Log("can't hide the overlay: 0x%x", rc);
    g_Behind.Pid = g_Console.Pid = 0;
}

// the display reads a picture for as long as it's on screen. if it's taken away before that, the screen can flicker.
// the top screen even keeps the last one while it's hidden, and the layer with it. so it gets an empty one, and then
// none at all, while it's shown
static void RetirePictures(u64 behind_pid, u64 console_pid)
{
    if (!g_WasShown)
        return;
    if (const Result rc = Screen_Show(behind_pid, console_pid); R_FAILED(rc))
        Overlay_Log("can't show the overlay to close it: 0x%x", rc);
    const auto wait = [](const char* picture)
    {
        ScreenBuffer buffer;
        for (const u64 deadline = NowNs() + DisplayWaitNs; !Screen_GetBuffer(&buffer); svcSleepThread(DisplayPollNs))
            if (NowNs() >= deadline)
            {
                Overlay_Log("the display still reads %s", picture);
                return;
            }
    };
    wait("an old frame");
    // or the last one can flash up the next time
    u8* image = g_Images + g_Index * ImageSize;
    memset(image, 0, ImageSize);
    armDCacheFlush(image, ImageSize);
    (void)Screen_Present();
    wait("the last frame");
    Vi2PresentOptions options;
    vi2MakeBasicPresentOptions(&options, ScreenWidth, ScreenHeight, armGetSystemTick());
    options.flags &= ~1ull; // no picture
    const RetireIn in = { LayerId, (u32)g_Index, options };
    PresentOut out;
    if (const Result rc = tipcDispatchInOut(&g_Session, 228, in, out); R_FAILED(rc))
    {
        Overlay_Log("can't take the frames back from the display: 0x%x", rc);
        return;
    }
    g_Index = (g_Index + 1) % ScreenBufferCount;
    wait("the empty frame");
    svcSleepThread(3 * PictureNs);
}

void Screen_Close(u64 behind_pid, u64 console_pid)
{
    if (g_OpenSteps == std::ssize(Steps))
        RetirePictures(behind_pid, console_pid);
    while (g_OpenSteps > 0)
        if (const Step& step = Steps[--g_OpenSteps]; step.Close != nullptr)
            step.Close();
}
