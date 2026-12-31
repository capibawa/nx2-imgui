// runs the screen layer on a pc with a fake display service

#include "screen.h"
#include "nx2-imgui/overlay.h"
#include "../../check.h"
#include <algorithm>
#include <map>
#include <math.h>
#include <set>
#include <string.h>
#include <string>
#include <switch2/services/vi2.h>
#include <vector>

static struct
{
    std::map<Handle, std::string> Handles; // open ones, and what they are
    std::set<std::string> Things;          // that have to be undone
    std::vector<std::string> Sent;
    Handle LastHandle;
    int    Requests, FailAt;
    u64    FreeSlots, Behind, Console, Top;
    u64    Rates; // that the screen was asked for
    u64    SessionId;
    int    TakenIds;
    u32    FailRoute; // the value of 526 that doesn't work
    bool   Shows;     // the last one that did
    u32    PresentedSlot, PresentedImage;
    const u8* Shared;
    size_t SharedSize;
    std::vector<u8> Visible; // what the display sees of it, only what was flushed
    u32    Desc[32];

    // the display takes a new picture when it's done with a whole one
    bool   IsLive, WasShown;
    bool   CanHide; // like for a screenshot
    u64    Ns, TakesAt, SignalAt; // the last two are 0 if there is nothing to do
    int    OnScreen = -1, Next = -1;
    u32    Notifications;
    std::vector<std::string> Problems;
} g_Vi2;

static constexpr u64 PictureNs = 16666667;

static u64 NextPicture() { return (g_Vi2.Ns / PictureNs + 1) * PictureNs; }

static void Pass(u64 ns)
{
    g_Vi2.Ns += ns;
    if (g_Vi2.TakesAt != 0 && g_Vi2.Ns >= g_Vi2.TakesAt)
    {
        g_Vi2.OnScreen = g_Vi2.Next;
        g_Vi2.TakesAt = 0;
    }
}

static u64 GetFreeSlots()
{
    u64 free_slots = 0;
    for (int i = 0; i < ScreenBufferCount; i++)
        if (i != g_Vi2.OnScreen && (g_Vi2.TakesAt == 0 || i != g_Vi2.Next))
            free_slots |= 1ull << i;
    return free_slots;
}

// what must not happen while the display reads a picture
static void CheckOrder(const std::string& command, const void* in)
{
    if (command == "session 229" || command == "session 228")
    {
        const int slot = ((const u8*)in)[8];
        if ((GetFreeSlots() >> slot & 1) == 0)
            g_Vi2.Problems.push_back("a picture for a slot that the display still reads");
        g_Vi2.Next = command == "session 229" ? slot : -1;
        if (command == "session 228" && !g_Vi2.Things.contains("shown"))
            g_Vi2.Problems.push_back("the top screen keeps the last picture while it's hidden");
        g_Vi2.TakesAt = NextPicture();
    }
    if (command == "session 252" && g_Vi2.WasShown && !g_Vi2.Things.contains("shown"))
        g_Vi2.Problems.push_back("the top screen keeps a layer that is detached while it's hidden");
    if (g_Vi2.OnScreen < 0)
        return;
    if (command == "router 526" && *(const u32*)in == 1 && !g_Vi2.CanHide)
        g_Vi2.Problems.push_back("hidden with a picture on screen");
    if (command == "session 252" || command == "session 112" || command == "session 202" || command == "manager 324")
        g_Vi2.Problems.push_back(command + " with a picture on screen");
}

static Handle OpenHandle(const std::string& name)
{
    g_Vi2.Handles[++g_Vi2.LastHandle] = name;
    return g_Vi2.LastHandle;
}

static bool FailsNow() { return ++g_Vi2.Requests == g_Vi2.FailAt; }

void Overlay_Log(const char*, ...) {}
u64 armGetSystemTick() { return g_Vi2.Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
void svcSleepThread(s64 ns) { Pass(ns); }
Result svcClearEvent(Handle) { return 0; }
Result svcWaitSynchronizationSingle(Handle handle, u64 timeout)
{
    if (g_Vi2.Handles[handle] != "event")
        g_Vi2.Things.insert("a wait for something else");
    if (g_Vi2.SignalAt == 0 || g_Vi2.SignalAt > g_Vi2.Ns + timeout)
    {
        Pass(timeout);
        return KERNELRESULT(TimedOut);
    }
    Pass(g_Vi2.SignalAt - std::min(g_Vi2.SignalAt, g_Vi2.Ns));
    g_Vi2.SignalAt = 0;
    return 0;
}
void armDCacheFlush(void* data, size_t size)
{
    const u8* start = (const u8*)data;
    if (g_Vi2.Shared != nullptr && start >= g_Vi2.Shared && start + size <= g_Vi2.Shared + g_Vi2.SharedSize)
        memcpy(&g_Vi2.Visible[start - g_Vi2.Shared], start, size);
}
void vi2MakeBasicPresentOptions(Vi2PresentOptions* out, u32, u32, u64) { *out = {}; }
Result svcCloseHandle(Handle handle) { return g_Vi2.Handles.erase(handle) == 1 ? 0 : 1; }
void tipcCreate(TipcService* s, Handle handle) { s->session = handle; }
void tipcClose(TipcService* s)
{
    if (R_FAILED(svcCloseHandle(s->session)))
        g_Vi2.Things.insert("a handle closed twice");
    s->session = 0;
}
u64 smEncodeName(const char* name) { u64 out = 0; memcpy(&out, name, strlen(name)); return out; }
Result smGetServiceOriginal(Handle* out, u64 name)
{
    if (FailsNow())
        return 1;
    *out = OpenHandle(std::string((const char*)&name, strnlen((const char*)&name, 8)));
    return 0;
}

Result tipcDispatchImpl(TipcService* s, u32 id, const void* in, size_t in_size, void* out, size_t out_size, TipcDispatchParams params)
{
    const std::string service = g_Vi2.Handles.contains(s->session) ? g_Vi2.Handles[s->session] : "closed";
    const std::string command = service + " " + std::to_string(id);
    g_Vi2.Sent.push_back(command);
    if (FailsNow())
        return 1;
    if (out_size != 0)
        memset(out, 0, out_size);
    if (g_Vi2.IsLive)
        CheckOrder(command, in);

    static const std::map<std::string, std::string> opens =
    {
        { "manager 321", "process" }, { "manager 101", "session" }, { "manager 323", "memory" }, { "session 101", "display" },
        { "session 201", "layer" }, { "session 251", "attached" }, { "session 111", "selected" },
    };
    static const std::map<std::string, std::string> closes =
    {
        { "manager 322", "process" }, { "manager 102", "session" }, { "manager 324", "memory" }, { "session 102", "display" },
        { "session 202", "layer" }, { "session 252", "attached" }, { "session 112", "selected" },
    };
    if (command == "manager 101")
    {
        memcpy(&g_Vi2.SessionId, in, 8);
        if (g_Vi2.TakenIds-- > 0)
            return MAKERESULT(114, 9);
    }
    if (opens.contains(command))
        g_Vi2.Things.insert(opens.at(command));
    if (closes.contains(command))
        g_Vi2.Things.erase(closes.at(command));

    if (command == "vi2:v 1" || command == "vi2:m2 1" || command == "manager 101")
        params.out_objects->session = OpenHandle(command == "vi2:v 1" ? "manager" : command == "vi2:m2 1" ? "router" : "session");
    if (command == "session 11")
        *params.out_handles = OpenHandle("event");
    if (command == "session 212")
        *(u64*)out = g_Vi2.IsLive ? GetFreeSlots() : g_Vi2.FreeSlots;
    if (g_Vi2.IsLive && (command == "session 202" || command == "session 102"))
    {
        g_Vi2.Notifications |= command == "session 202" ? 1 << 2 : 1 << 1;
        g_Vi2.SignalAt = NextPicture();
    }
    if (command == "session 21")
    {
        memset((void*)params.buffers[0].ptr, 0, params.buffers[0].size);
        memcpy((void*)params.buffers[0].ptr, &g_Vi2.Notifications, sizeof(g_Vi2.Notifications));
        g_Vi2.Notifications = 0;
    }
    if (command == "manager 323")
    {
        memcpy(&g_Vi2.Shared, (const u8*)in + 8, 8);
        memcpy(&g_Vi2.SharedSize, (const u8*)in + 16, 8);
        g_Vi2.Visible.assign(g_Vi2.Shared, g_Vi2.Shared + g_Vi2.SharedSize);
    }
    if (command == "session 301")
    {
        const u64* words = (const u64*)in;
        g_Vi2.Rates = (g_Vi2.Rates & ~words[2]) | words[1];
    }
    if (command == "manager 241")
        memcpy(g_Vi2.Desc, (const u8*)in + 8, sizeof(g_Vi2.Desc));
    if (command == "session 229")
        memcpy(&g_Vi2.PresentedSlot, (const u8*)in + 8, 8);
    if (command == "router 526")
    {
        if (g_Vi2.FailRoute == *(const u32*)in)
            return 1;
        g_Vi2.Shows = *(const u32*)in == 2;
        g_Vi2.WasShown |= *(const u32*)in == 2;
        if (*(const u32*)in == 2)
            g_Vi2.Things.insert("shown");
        else
            g_Vi2.Things.erase("shown");
    }
    if (command == "router 521")
        memcpy(memcmp(in, "screen0", 8) == 0 ? &g_Vi2.Behind : memcmp(in, "screen1", 8) == 0 ? &g_Vi2.Console : &g_Vi2.Top, (const u8*)in + 16, 8);
    return 0;
}

// where the display reads a pixel, in blocks of 16x128 pixels
static size_t PlaceOf(u32 x, u32 y)
{
    const u32 b = x * 4;
    const size_t gob = (size_t)((y >> 7) * 120 + (b >> 6)) * 16 + (y >> 3 & 15);
    return gob * 512 + ((b >> 5 & 1) << 8 | (y >> 2 & 1) << 7 | (b >> 4 & 1) << 6 | (y & 3) << 4 | (b & 15));
}

static void TestBlocks()
{
    static constexpr int width = ScreenWidth, height = ScreenHeight;
    static constexpr size_t size = 120 * 64 * 1152;
    g_Vi2.FreeSlots = 3;
    Check(R_SUCCEEDED(Screen_Open()), "it opens at 1080p");
    const u32 expected[10] = { 0x402, 1079 << 16 | 1919, 0, size, 0, 0, 0xE4030608, 0, 120, 4 };
    Check(memcmp(g_Vi2.Desc, expected, sizeof(expected)) == 0 && g_Vi2.SharedSize == size * 2, "it describes blocks to the display");

    const auto is_same = [&](int image, const u32* pixels, int x0, int y0, int x1, int y1)
    {
        bool same = true;
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++)
            {
                const bool inside = x >= x0 && x < x1 && y >= y0 && y < y1;
                u32 shown;
                memcpy(&shown, &g_Vi2.Visible[image * size + PlaceOf(x, y)], 4);
                same &= shown == (inside ? pixels[y % ScreenStripHeight * width + x] : 0);
            }
        return same;
    };
    ScreenBuffer buffer;
    (void)Screen_GetBuffer(&buffer);
    for (int i = 0; i < width * ScreenStripHeight; i++)
        buffer.Strips[0].Pixels[i] = 0xFF000000 | (i + 1);
    for (int y = 0; y < height; y += ScreenStripHeight)
        Screen_Copy(buffer.Strips[0], 0, y, width, std::min(y + ScreenStripHeight, height));
    Check(is_same(0, buffer.Strips[0].Pixels, 0, 0, width, height), "every pixel is where the display reads it");
    Check(is_same(1, buffer.Strips[0].Pixels, 0, 0, 0, 0), "the other buffer stays as it is");
    (void)Screen_Present();
    (void)Screen_GetBuffer(&buffer);
    Screen_Copy(buffer.Strips[0], 32, 1056, 96, height);
    Check(is_same(1, buffer.Strips[0].Pixels, 32, 1056, 96, height), "a part can be copied");
    Screen_Close(50, 40);
    (void)Screen_Open();
    (void)Screen_GetBuffer(&buffer);
    for (int i = 0; i < width * ScreenStripHeight; i++)
        buffer.Strips[0].Pixels[i] = 0xFF000000 | (i + 1);
    for (int y = 120, end; y < 264; y = end)
    {
        end = std::min((y / ScreenStripHeight + 1) * ScreenStripHeight, 264);
        Screen_Copy(buffer.Strips[0], 16, y, 48, end);
    }
    Check(is_same(0, buffer.Strips[0].Pixels, 16, 120, 48, 264), "a part of several blocks can be copied");
    (void)Screen_Present();
    (void)Screen_GetBuffer(&buffer);
    // each thread has its own strip, also when both are in the same block
    std::fill_n(buffer.Strips[1].Pixels, width * ScreenStripHeight, 0xFF123456);
    Screen_Copy(buffer.Strips[1], 16, ScreenStripHeight, 48, ScreenStripHeight * 2);
    Screen_Copy(buffer.Strips[0], 16, 0, 48, ScreenStripHeight);
    std::vector<u32> both(width * height);
    for (int y = 0; y < ScreenStripHeight * 2; y++)
        for (int x = 16; x < 48; x++)
            both[y * width + x] = y < ScreenStripHeight ? 0xFF000000 | (y * width + x + 1) : 0xFF123456;
    bool same = true;
    for (int i = 0; i < width * height; i++)
        same &= memcmp(&g_Vi2.Visible[size + PlaceOf(i % width, i / width)], &both[i], 4) == 0;
    Check(same, "two strips don't get into each other's way");
    Screen_Close(50, 40);
}

static void TestColors()
{
    // what the display shows of a pixel
    const auto show = [](u32 pixel, int channel, float behind)
    {
        const float alpha = (pixel >> 24) / 255.0f, color = (pixel >> channel * 8 & 0xFF) / 255.0f;
        return 255 * powf(powf(color, 2.2f) + powf(behind, 2.2f) * (1 - alpha), 1 / 2.2f);
    };
    (void)Screen_Open();
    ScreenBuffer buffer;
    (void)Screen_GetBuffer(&buffer);
    bool same = true, solid = true;
    // the fps display's background, its boxes, its small text, and the edge of a window, and one that can't be seen
    for (const u32 pixel : { 0xB2140E0Cu, 0x1EFFFFFFu, 0x96FFFFFFu, 0x80262626u, 0xBB393433u, 0x00FFFFFFu })
    {
        buffer.Strips[0].Pixels[0] = pixel;
        buffer.Strips[0].Pixels[1] = pixel | 0xFF000000;
        Screen_Copy(buffer.Strips[0], 0, 0, 16, 8);
        u32 shown[2];
        memcpy(shown, &g_Vi2.Visible[0], sizeof(shown));
        const float alpha = (pixel >> 24) / 255.0f;
        for (int i = 0; i < 3; i++)
            for (const float behind : { 0.15f, 1.0f })
                same &= fabsf(show(shown[0], i, behind) - ((pixel >> i * 8 & 0xFF) * alpha + 255 * behind * (1 - alpha))) < 6;
        solid &= shown[1] == buffer.Strips[0].Pixels[1];
    }
    Check(same, "translucent pixels look like they do in other programs");
    Check(solid, "solid ones stay as they are");
    Screen_Close(50, 40);
}

static void TestClose()
{
    // right after a picture, and at any time in between. a hud without anything to show is hidden before
    for (const bool hidden : { false, true })
    for (const u64 wait : { 0, 3000000, 16000000, 17000000, 100000000 })
    {
        g_Vi2 = {};
        g_Vi2.IsLive = true;
        (void)Screen_Open();
        for (int i = 0; i < 2; i++)
        {
            ScreenBuffer buffer;
            while (!Screen_GetBuffer(&buffer))
                Pass(1000000);
            std::fill_n(buffer.Strips[0].Pixels, ScreenWidth * ScreenStripHeight, 0xFFFFFFFF);
            Screen_Copy(buffer.Strips[0], 0, 0, ScreenWidth, ScreenStripHeight);
            (void)Screen_Present();
            (void)Screen_Show(50, 40);
            Pass(i == 0 ? PictureNs : wait);
        }
        g_Vi2.CanHide = true;
        if (hidden)
            Screen_Hide();
        g_Vi2.CanHide = false;
        // another program came to the front
        const u64 start = g_Vi2.Ns;
        Screen_Close(60, 40);
        Check(g_Vi2.Behind == 60 && g_Vi2.Console == 40, "the right programs are behind it until it's closed");
        for (const std::string& problem : g_Vi2.Problems)
            printf("%.0f ms after a picture: %s\n", wait / 1e6, problem.c_str());
        Check(g_Vi2.Problems.empty(), "the display is done with the pictures before they are taken away");
        Check(g_Vi2.Ns - start < 220000000, "closing doesn't take long");
        Check(g_Vi2.Things.empty() && g_Vi2.Handles.empty(), "it leaves nothing behind");
    }

    g_Vi2 = {};
    (void)Screen_Open();
    (void)Screen_Present();
    (void)Screen_Show(50, 40);
    Screen_Close(50, 40);
    Check(g_Vi2.Ns < 500000000 && g_Vi2.Things.empty() && g_Vi2.Handles.empty(), "it also closes if the display never answers");
}

int main()
{
    Check(R_SUCCEEDED(Screen_Init()), "it gets the memory for the screen");
    TestBlocks();
    g_Vi2 = {};
    TestColors();
    TestClose();
    g_Vi2 = {};

    g_Vi2.TakenIds = 2;
    Check(R_SUCCEEDED(Screen_Open()) && g_Vi2.Top == g_Vi2.SessionId, "it opens even if the display kept old layers");
    const u64 taken = g_Vi2.SessionId;
    Screen_Close(50, 40);
    Check(g_Vi2.Things.empty() && g_Vi2.Handles.empty() && g_Vi2.Top != taken, "nothing of it stays on the top screen");
    g_Vi2.TakenIds = 0;

    Check(R_SUCCEEDED(Screen_Open()) && g_Vi2.Things.size() == 7 && g_Vi2.SessionId == taken - 2, "it opens a layer");
    Check(!g_Vi2.Things.contains("shown"), "nothing is shown yet");

    ScreenBuffer first, second;
    g_Vi2.FreeSlots = 0b01;
    Check(Screen_GetBuffer(&first) && first.Index == 0, "the first buffer can be drawn to");
    Check(std::all_of(g_Vi2.Shared, g_Vi2.Shared + g_Vi2.SharedSize, [](u8 value) { return value == 0; }), "buffers start out transparent");
    Check(R_SUCCEEDED(Screen_Present()) && g_Vi2.PresentedSlot == 0 && g_Vi2.PresentedImage == 1, "it presents the first buffer");
    Check(!Screen_GetBuffer(&second) && second.Index == 1, "the second one isn't free yet");
    g_Vi2.FreeSlots = 0b10;
    Check(Screen_GetBuffer(&second), "until the display is done with it");
    Check(R_SUCCEEDED(Screen_Present()) && g_Vi2.PresentedSlot == 1 && g_Vi2.PresentedImage == 2 && !Screen_GetBuffer(&first) && first.Index == 0, "the buffers take turns");

    const size_t sent_before = g_Vi2.Sent.size();
    Screen_Ask120Hz(true);
    Screen_Ask120Hz(true);
    Check(g_Vi2.Rates == 2 && g_Vi2.Sent.size() == sent_before + 1, "it asks for 120 hz once");
    Screen_Ask120Hz(false);
    Check(g_Vi2.Rates == 0, "and takes it back");
    Screen_Ask120Hz(true);

    Check(R_SUCCEEDED(Screen_Show(50, 40)) && g_Vi2.Things.contains("shown") && g_Vi2.Behind == 50, "it shows the layer above a program");
    Check(g_Vi2.Console == 40, "the console's own ui is between them");
    size_t sent = g_Vi2.Sent.size();
    Check(R_SUCCEEDED(Screen_Show(50, 40)) && g_Vi2.Sent.size() == sent, "nothing is sent while that stays the same");
    Check(R_SUCCEEDED(Screen_Show(60, 40)) && g_Vi2.Behind == 60 && g_Vi2.Console == 40, "another program can come to the front");
    g_Vi2.FailAt = g_Vi2.Requests + 1;
    Check(R_SUCCEEDED(Screen_Show(70, 40)) && g_Vi2.Behind == 60 && R_SUCCEEDED(Screen_Show(70, 40)) && g_Vi2.Behind == 70, "it tries again if the program wasn't ready");
    Screen_Hide();
    Check(!g_Vi2.Things.contains("shown"), "it hides the layer");
    (void)Screen_Show(70, 40);
    Check(g_Vi2.Console == 40, "both programs are still behind it when it's shown again");
    Screen_Close(50, 40);
    Check(g_Vi2.Things.empty() && g_Vi2.Handles.empty() && g_Vi2.Rates == 0, "it leaves nothing behind");

    // a failed request doesn't change what the next layer does
    for (const u32 failed : { 2u, 1u })
    {
        g_Vi2.FailRoute = failed;
        (void)Screen_Open();
        (void)Screen_Show(50, 40);
        Screen_Close(50, 40);
        g_Vi2.FailRoute = g_Vi2.Behind = g_Vi2.Console = 0;
        (void)Screen_Open();
        Check(R_SUCCEEDED(Screen_Show(50, 40)) && g_Vi2.Behind == 50 && g_Vi2.Console == 40 && g_Vi2.Shows, failed == 2 ? "it shows after it couldn't" : "it shows after it couldn't be hidden");
        Screen_Close(50, 40);
    }

    const int requests = [] { g_Vi2.Requests = 0; g_Vi2.FailAt = 0; (void)Screen_Open(); const int count = g_Vi2.Requests; Screen_Close(50, 40); return count; }();
    bool clean = true;
    int opened = 0;
    for (int i = 1; i <= requests; i++)
    {
        g_Vi2.Requests = 0;
        g_Vi2.FailAt = i;
        const bool ok = R_SUCCEEDED(Screen_Open());
        opened += ok;
        clean &= ok || (g_Vi2.Things.empty() && g_Vi2.Handles.empty());
        g_Vi2.FailAt = 0;
        Screen_Close(50, 40);
        clean &= g_Vi2.Things.empty() && g_Vi2.Handles.empty();
    }
    // the clean up of an earlier crash
    Check(clean && opened == 1, "it cleans up wherever opening fails");

    return CheckResult();
}
