// runs a plugin on a pc, with a fake overlay

#include "nx2-imgui/notify.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include "../../check.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "image.h"
#include "link.h"
#include "log.h"
#include "picture.h"
#include "session.h"
#include "plugin_picture.h"
#include "ui.h"
#include "refresh_rate.h"
#include <algorithm>
#include <cmath>
#include <deque>
#include <functional>
#include <kaihen.h>
#include <kaihen/plugin.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <utility>

static constexpr Result HostGone = 1;

static struct
{
    u64         Ns;
    int         HostStartsAt; // attempts until then fail
    int         Attempts, Requests, OpenServices, OpenMemory, Closes, Backs;
    void*       Memory;
    size_t      MemorySize; // that the overlay mapped
    void*       Shared[3]; // by handle
    LinkConnect Info;
    LinkDone    Done;
    LinkNotification Notification;
    Result      NotifyResult;
    std::string Log;
    PluginPicture Picture;
    const char* PictureError;
    std::function<Result(int count, DrawRequest* out)> Next;
} g_Host;

static constexpr Handle ControlSession = 9;
enum : u32 { Hen_CreateSession, Hen_RequestExit, Hen_Application };

static struct
{
    bool               HasService;
    ThreadFunc         Thread;
    Result             ThreadError;
    int                OpenThreads, OpenRuntimes;
    std::deque<u32>    Requests;
    std::vector<Result> Answers;
} g_Hen;

u64 armGetSystemTick() { return g_Host.Ns += 1000; }
u64 armTicksToNs(u64 tick) { return tick; }
static std::function<void()> g_OnSleep;
void svcSleepThread(s64 ns)
{
    g_Host.Ns += ns;
    if (g_OnSleep)
        g_OnSleep();
}
static bool g_IsReady; // kaihen knows it
static int  g_ReadyCalls;
Result svcSignalEvent(Handle) { g_IsReady = true; return 0; }
void Plugin_OnReady() { g_ReadyCalls += g_IsReady && g_Hen.OpenRuntimes == 1; }
Result svcCloseHandle(Handle) { return 0; }
Result svcCreateSession(Handle*, Handle*, u32, u64) { return 1; } // nobody can connect to a plugin
Result pluginRuntimeInitialize(Handle*) { g_Hen.HasService = false; g_Hen.OpenRuntimes++; return 0; }
Result pluginRuntimeInitializeWithService(Handle*, Handle* control)
{
    g_Hen.HasService = true;
    g_Hen.OpenRuntimes++;
    *control = ControlSession;
    return 0;
}
void pluginRuntimeExit() { g_Hen.OpenRuntimes--; }
// kaihen only gives the main thread 8 KB
static size_t g_StackSize = 0x2000;
static bool   g_HasStack = true; // for imgui, whenever something was drawn
int pluginRunWithStack(int (*entry)(void* context), void* context, size_t stack_size)
{
    g_StackSize = stack_size;
    const int rc = entry(context);
    g_StackSize = 0x2000;
    return rc;
}
// there is no real thread. it runs whenever hen sent something, until it would wait
Result threadCreate(Thread*, ThreadFunc entry, void*, void*, size_t, int, int)
{
    if (R_FAILED(g_Hen.ThreadError))
        return g_Hen.ThreadError;
    g_Hen.Thread = entry;
    g_Hen.OpenThreads++;
    return 0;
}
Result threadStart(Thread*) { return 0; }
Result threadWaitForExit(Thread*) { return 0; }
Result threadClose(Thread*) { g_Hen.OpenThreads--; return 0; }
Result svcCancelSynchronization(Handle) { return 0; }
Result Session_Receive(const Handle* sessions, int count, u64, int* out_index, Message* out)
{
    if (g_Hen.Requests.empty() || count != 1 || sessions[0] != ControlSession)
        return KERNELRESULT(Cancelled);
    *out_index = 0;
    *out = { MessageType_Request, g_Hen.Requests.front() };
    g_Hen.Requests.pop_front();
    return 0;
}
Result Session_Reply(Handle, Result result, const void*, size_t, Handle) { g_Hen.Answers.push_back(result); return 0; }
static void SendControl(u32 command)
{
    g_Hen.Requests.push_back(command);
    g_Hen.Thread(nullptr);
}
void Log_SetName(const char*) {}
void Log_Exit() {}
void Overlay_Log(const char* fmt, ...)
{
    char line[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    g_Host.Log += line;
}
Result smGetService(Service*, const char*) { g_Host.OpenServices++; return 0; }
void serviceClose(Service*) { g_Host.OpenServices--; }
Result kaihenAttachProcess(Service*) { return 0; }
Result kaihenOpenHomebrewSession(Service*, Service*) { g_Host.OpenServices++; return 0; }
Result henOpenPlugin(Service*, const HenPluginName* name, Service*)
{
    if (++g_Host.Attempts <= g_Host.HostStartsAt || strcmp(name->name, "nx2-imgui") != 0)
        return HostGone;
    g_Host.OpenServices++;
    return 0;
}
static bool g_HasRoom = true, g_CanShareMore = true;
static size_t g_LargestShare = SIZE_MAX;
Result tmemCreateFromMemory(TransferMemory* t, void* memory, size_t size, u32 perm)
{
    if ((size > LinkFirstMemorySize && !g_CanShareMore) || size > g_LargestShare)
        return 1;
    g_Host.OpenMemory++;
    *t = { (Handle)(g_Host.Shared[1] == nullptr ? 1 : 2), size, perm };
    g_Host.Shared[t->handle] = memory;
    return 0;
}
bool Heap_HasRoom(size_t) { return g_HasRoom; }
Result plInitialize(PlServiceType) { g_Host.OpenServices++; return 0; }
Service* plGetServiceSession() { return nullptr; }
Result plGetSharedFontByType(PlFontData* font, PlSharedFontType type)
{
    if (type == PlSharedFontType_KO)
        return 0x77;
    const ImFontConfig& real = *ImGui::GetIO().Fonts->Fonts[0]->Sources[0];
    *font = { .size = (u32)real.FontDataSize, .address = real.FontData };
    return 0;
}
Result tmemClose(TransferMemory* t) { g_Host.OpenMemory--; g_Host.Shared[t->handle] = nullptr; return 0; }

Result serviceDispatchImpl(Service*, u32 id, const void* in, size_t, void* out, size_t, ServiceDispatchParams params)
{
    if (id == LinkCommand_Connect)
    {
        memcpy(&g_Host.Info, in, sizeof(g_Host.Info));
        g_Host.Picture.Clear();
        if (g_Host.Attempts == g_Host.HostStartsAt + 1)
            return LinkResult_WrongVersion;
        g_Host.Memory = g_Host.Shared[params.in_handles[0]];
        g_Host.MemorySize = LinkFirstMemorySize;
        return params.in_num_handles == 1 && g_Host.Memory != nullptr ? 0 : 1;
    }
    if (id == LinkCommand_SetMemory)
    {
        LinkMemory memory;
        memcpy(&memory, in, sizeof(memory));
        const bool is_other = params.in_num_handles == 1 && g_Host.Shared[params.in_handles[0]] != g_Host.Memory;
        g_Host.Memory = g_Host.Shared[params.in_handles[0]];
        g_Host.MemorySize = memory.Size;
        return is_other && g_Host.Memory != nullptr ? 0 : 1;
    }
    if (id == LinkCommand_Notify)
    {
        memcpy(&g_Host.Notification, in, sizeof(g_Host.Notification));
        return g_Host.NotifyResult;
    }
    if (id == LinkCommand_CloseMenu)
    {
        g_Host.Closes++;
        return 0;
    }
    if (id == LinkCommand_GoBack)
    {
        g_Host.Backs++;
        return 0;
    }
    memcpy(&g_Host.Done, in, sizeof(g_Host.Done));
    if (g_Host.Done.PictureSize != 0)
        g_Host.PictureError = g_Host.Done.PictureSize <= g_Host.MemorySize ? g_Host.Picture.Read(g_Host.Memory, g_Host.Done.PictureSize) : "it's larger than the memory";
    DrawRequest request = {};
    const Result rc = g_Host.Next(g_Host.Requests++, &request);
    memcpy(out, &request, sizeof(request));
    return rc;
}

static int  g_Huds, g_Menus;
static bool g_StopNow;
static std::vector<int> g_MenusAtOpen; // how many were drawn before each opening

static int  g_RectCount;

static void OpenMenu() { g_MenusAtOpen.push_back(g_Menus); }

static void DrawHud()
{
    g_Huds++;
    g_HasStack &= g_StackSize >= 0x10000;
    // windows are hidden in their first frame
    ImGui::GetForegroundDrawList()->AddText(ImVec2(10, 10), IM_COL32_WHITE, "hud");
}

static void DrawMenu()
{
    g_Menus++;
    g_HasStack &= g_StackSize >= 0x10000;
    ImGui::GetForegroundDrawList()->AddText(ImVec2(10, 50), IM_COL32_WHITE, "menu");
    if (g_StopNow)
        Overlay_Stop();
}

// returns how often it was drawn, or 0 if it's too large to send
static bool g_LightTheme;

static int DrawPicture(const InputState& in, const std::function<void()>& draw)
{
    static std::string picture(LinkMaxMemorySize, 0);
    int count = 0;
    Ui_Draw(in, { .LightTheme = g_LightTheme, .Width = 1280, .Height = 720 }, [&] { draw(); count++; });
    g_Host.Ns += 16000000;
    return Picture_Write(picture.data(), picture.size()) != 0 ? count : 0;
}

static ImGuiWindow* GetWindow() { return ImGui::FindWindowByName("Test"); }

static void BeginWindow()
{
    ImGui::SetNextWindowSize(ImVec2(400, 300));
    ImGui::Begin("Test");
}

static void DrawText(int lines)
{
    for (int i = 0; i < lines; i++)
        ImGui::Text("line %d", i);
}

static void TestTitleBar()
{
    const auto arrow = []
    {
        ImGui::Begin("Arrow", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::Button("first");
        ImGui::Button("second");
        ImGui::End();
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, arrow);
    ImGuiWindow* window = ImGui::FindWindowByName("Arrow");
    const ImVec2 arrow_pos = window->TitleBarRect().GetBL();
    // closed and opened, and then b and down
    for (int i = 0; i < 40; i++)
        DrawPicture({ .Buttons = i < 20 || i % 10 >= 3 ? 0 : i < 30 ? (u64)HidNpadButton_B : (u64)HidNpadButton_Down, .Touching = i < 20 && i % 10 < 3, .TouchX = arrow_pos.x + 12, .TouchY = arrow_pos.y - 10 }, arrow);
    Check(!window->Collapsed && ImGui::GetCurrentContext()->NavId == window->GetID("second"), "after a tap on the arrow of a window, b goes back to what is below it");
}

static void TestScrolling()
{
    static constexpr InputState down = { .StickR = { 0, -JOYSTICK_MAX } };
    const auto only_text = []
    {
        BeginWindow();
        DrawText(100);
        ImGui::End();
    };
    const auto far_apart = []
    {
        BeginWindow();
        for (int i = 0; i < 4; i++)
        {
            ImGui::Button(std::to_string(i).c_str());
            DrawText(30);
        }
        ImGui::End();
    };
    const auto buttons = []
    {
        BeginWindow();
        for (int i = 0; i < 40; i++)
            ImGui::Button(std::to_string(i).c_str());
        ImGui::End();
    };
    const auto no_nav = []
    {
        BeginWindow();
        ImGui::End();
        ImGui::Begin("Without a highlight", nullptr, ImGuiWindowFlags_NoNav);
        ImGui::SetWindowFocus();
        ImGui::End();
    };

    for (int i = 0; i < 30; i++)
        DrawPicture(i < 5 ? InputState{} : down, only_text);
    Check(GetWindow()->Scroll.y > 300, "a window with only text can be scrolled");

    Ui_Reopen();
    for (int i = 0; i < 5; i++)
        DrawPicture({}, buttons);
    ImGui::SetScrollY(GetWindow(), 0);
    ImGui::GetCurrentContext()->NavInputSource = ImGuiInputSource_Keyboard; // as after the start
    Ui_Reopen();
    for (int i = 0; i < 20; i++)
        DrawPicture(down, buttons);
    Check(ImGui::GetCurrentContext()->NavCursorVisible && GetWindow()->Scroll.y > 0, "the highlight stays if the right stick is used first");
    const ImVec2 corner = GetWindow()->InnerRect.Min;
    for (int i = 0; i < 5; i++)
        DrawPicture({ .Touching = true, .TouchX = corner.x + 15, .TouchY = corner.y + 100 }, buttons);
    const bool was_held = ImGui::GetActiveID() != 0;
    Ui_Reopen();
    for (int i = 0; i < 5; i++)
        DrawPicture({}, buttons);
    Check(was_held && ImGui::GetCurrentContext()->NavCursorVisible, "and if a finger was on a button when the menu closed");

    // as in imgui, the right stick only scrolls, and the d-pad goes on from what is in view
    const auto is_in_view = []
    {
        const float y = ImGui::WindowRectRelToAbs(GetWindow(), GetWindow()->NavRectRel[0]).GetCenter().y;
        return y > GetWindow()->InnerRect.Min.y && y < GetWindow()->InnerRect.Max.y;
    };
    const auto start = [&](const std::function<void()>& draw)
    {
        DrawPicture({}, draw);
        ImGui::SetScrollY(GetWindow(), 0);
        DrawPicture({}, draw);
        ImGui::NavInitWindow(GetWindow(), true);
        for (int i = 0; i < 5; i++)
            DrawPicture({}, draw);
    };
    start(buttons);
    const ImGuiID first = ImGui::GetCurrentContext()->NavId;
    for (int i = 0; i < 20; i++)
        DrawPicture(down, buttons);
    Check(first != 0 && ImGui::GetCurrentContext()->NavId == first && !is_in_view(), "the right stick scrolls without moving the highlight");
    const float y = GetWindow()->Scroll.y;
    for (int i = 0; i < 5; i++)
        DrawPicture({ .Buttons = i == 0 ? (u64)HidNpadButton_Down : 0 }, buttons);
    Check(ImGui::GetCurrentContext()->NavId != first && is_in_view() && fabsf(GetWindow()->Scroll.y - y) < 50, "then the d-pad goes on in view");

    int presses = 0;
    const auto counted = [&]
    {
        BeginWindow();
        for (int i = 0; i < 40; i++)
            presses += ImGui::Button(std::to_string(i).c_str());
        ImGui::End();
    };
    const auto press_a = [&]
    {
        for (int i = 0; i < 5; i++)
            DrawPicture({ .Buttons = i < 2 ? (u64)HidNpadButton_A : 0 }, counted);
        return presses;
    };
    start(counted);
    for (int i = 0; i < 20; i++)
        DrawPicture(down, counted);
    const float pressed_y = GetWindow()->Scroll.y;
    const bool was_out = !is_in_view();
    Check(was_out && press_a() == 0 && is_in_view() && GetWindow()->Scroll.y == pressed_y, "a only brings the highlight back into view");
    Check(press_a() == 1, "and the next one presses what has it");
    int tall_presses = 0;
    const auto tall = [&]
    {
        BeginWindow();
        tall_presses += ImGui::Button("tall", ImVec2(100, 1000));
        ImGui::End();
    };
    start(tall);
    for (int i = 0; i < 5; i++)
        DrawPicture({ .Buttons = i < 2 ? (u64)HidNpadButton_A : 0 }, tall);
    Check(tall_presses == 1, "a presses an item that is taller than the window");

    // a menu that only draws what is in view
    const auto culled = [&]
    {
        BeginWindow();
        for (int i = 0; i < 100; i++)
            if (ImGui::IsRectVisible(ImVec2(100, 40)))
                ImGui::Button(std::to_string(i).c_str(), ImVec2(100, 40));
            else
                ImGui::Dummy(ImVec2(100, 40));
        ImGui::End();
    };
    start(culled);
    for (int i = 0; i < 40; i++)
        DrawPicture(i < 30 ? down : InputState{}, culled);
    const float culled_y = GetWindow()->Scroll.y;
    for (int i = 0; i < 5; i++)
        DrawPicture({ .Buttons = i == 0 ? (u64)HidNpadButton_Down : 0 }, culled);
    Check(culled_y > 500 && is_in_view() && fabsf(GetWindow()->Scroll.y - culled_y) < 50, "also if the menu leaves out what is out of view");
    start(counted);
    for (int i = 0; i < 20; i++)
        DrawPicture(down, counted);
    // y goes to the title bar
    for (int i = 0; i < 10; i++)
        DrawPicture({ .Buttons = i < 2 ? (u64)HidNpadButton_Y : 0 }, counted);
    const bool was_title = ImGui::GetCurrentContext()->NavLayer == ImGuiNavLayer_Menu && GetWindow()->Scroll.y > 0;
    press_a();
    const bool was_closed = GetWindow()->Collapsed;
    press_a();
    Check(was_title && was_closed && !GetWindow()->Collapsed && presses == 1, "a presses the arrow of a window that is scrolled");
    for (int i = 0; i < 10; i++)
        DrawPicture({ .Buttons = i < 2 ? (u64)HidNpadButton_B : 0 }, counted);

    // a finger scrolled to where only text is
    start(far_apart);
    ImGui::SetNavCursorVisible(false);
    ImGui::SetScrollY(GetWindow(), 200);
    DrawPicture({}, far_apart);
    const float text_y = GetWindow()->Scroll.y;
    for (int i = 0; i < 10; i++)
        DrawPicture({ .Buttons = i == 0 ? (u64)HidNpadButton_A : 0 }, far_apart);
    Check(text_y > 0 && ImGui::GetCurrentContext()->NavCursorVisible && GetWindow()->Scroll.y == text_y, "showing the highlight again doesn't jump where only text is in view");

    // a list in a window that scrolls too
    int hidden = 0, shown = 0;
    const auto list = [&]
    {
        const auto draw_button = [&](const char* name)
        {
            if (ImGui::Button(name, ImVec2(100, 40)))
                (ImGui::GetItemRectMax().y > GetWindow()->InnerRect.Min.y ? shown : hidden)++;
        };
        BeginWindow();
        ImGui::BeginChild("list", ImVec2(300, 100), ImGuiChildFlags_NavFlattened);
        draw_button("in the list");
        ImGui::EndChild();
        for (int i = 0; i < 20; i++)
            draw_button(std::to_string(i).c_str());
        ImGui::End();
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, list);
    ImGui::NavInitWindow(GetWindow(), true);
    for (int i = 0; i < 5; i++)
        DrawPicture({}, list);
    // a finger scrolled it
    ImGui::SetNavCursorVisible(false);
    ImGui::SetScrollY(GetWindow(), 150);
    for (int i = 0; i < 20; i++)
        DrawPicture({ .Buttons = i % 10 == 5 ? (u64)HidNpadButton_A : 0 }, list);
    Check(hidden == 0 && shown == 1, "a button doesn't press what was scrolled out of view together with its list");

    for (int i = 0; i < 5; i++)
        DrawPicture({}, no_nav);
    presses = 0;
    for (int i = 0; i < 8; i++)
    {
        DrawPicture({ .Buttons = i % 2 == 0 ? (u64)HidNpadButton_A : 0 }, no_nav);
        presses += ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
    }
    Check(presses == 4, "a window without a highlight gets all presses");

    int count = 4;
    const auto rows = [&]
    {
        ImGui::Begin("Rows", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
        BeginList("rows", 300, count, 2.5f);
        for (int i = 0; i < count; i++)
        {
            ImGui::PushID(i);
            const ImVec2 start = ImGui::GetCursorPos();
            DragArea(200);
            ImGui::SetCursorPos(ImVec2(start.x + 200 + Gap, start.y + (RowHeight - ControlHeight) / 2));
            ImGui::Button("on", ImVec2(80, ControlHeight));
            EndRow(start);
            ImGui::PopID();
        }
        EndList();
        ImGui::End();
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, rows);
    const ImVec2 list_end = ImGui::FindWindowByName("Rows")->DC.ChildWindows[0]->InnerRect.GetBL();
    for (int i = 0; i < 20; i++)
        DrawPicture({ .Buttons = i == 10 ? (u64)HidNpadButton_A : 0, .Touching = i < 3, .TouchX = list_end.x + 50, .TouchY = list_end.y - 10 }, rows);
    Check(ImGui::GetCurrentContext()->NavCursorVisible && ImGui::GetCurrentContext()->NavIdIsAlive, "after a tap on a row that is cut off, a controller goes on at its button");
    // also after one on a row that goes away, or in a menu that then shows something else, first only text
    const auto draw_later = [&](int picture)
    {
        ImGui::Begin("Later");
        ImGui::Text("Loading");
        if (picture >= 20)
            ImGui::Button("done");
        ImGui::End();
    };
    for (const bool is_other : { false, true })
    {
        count = 4;
        for (int i = 0; i < 40; i++)
        {
            if (i == 10)
                count = 1;
            DrawPicture({ .Buttons = i == 30 ? (u64)HidNpadButton_A : 0, .Touching = i >= 5 && i < 8, .TouchX = list_end.x + 50, .TouchY = list_end.y - 10 }, [&] { is_other && i >= 10 ? draw_later(i) : rows(); });
        }
        Check(ImGui::GetCurrentContext()->NavCursorVisible && ImGui::GetCurrentContext()->NavIdIsAlive, is_other ? "and also in a menu that then shows something else" : "and also if the row is gone");
    }
}

static int  g_DrawCount; // of the last picture
static bool g_AllSent = true;
// draws all letters in these sizes, and returns how many of them have no place in the texture
static int CountMissing(std::initializer_list<float> sizes)
{
    std::string text;
    for (char c = '!'; c <= '~'; c++)
        text += c;
    g_DrawCount = DrawPicture({}, [&]
    {
        ImGui::SetNextWindowSize(ImVec2(1280, 720));
        ImGui::Begin("Letters");
        for (const float size : sizes)
        {
            ImGui::PushFont(nullptr, size);
            ImGui::TextUnformatted(text.c_str());
            ImGui::PopFont();
        }
        ImGui::End();
    });
    g_AllSent = g_AllSent && g_DrawCount != 0;
    int missing = 0;
    for (const float size : sizes)
        for (const char c : text)
            missing += ImGui::GetIO().Fonts->Fonts[0]->GetFontBaked(size)->FindGlyphNoFallback(c) == nullptr;
    return missing;
}

static void TestMouse()
{
    int clicks = 0, others = 0;
    const auto window = [&]
    {
        BeginWindow();
        for (int i = 0; i < 40; i++)
            clicks += ImGui::Button(std::to_string(i).c_str(), ImVec2(300, 30));
        others += ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        ImGui::End();
    };
    Ui_Reopen();
    for (int i = 0; i < 5; i++)
        DrawPicture({}, window);
    ImGui::SetScrollY(GetWindow(), 0);
    InputState in = { .Mouse = MouseSide_Left, .MouseX = GetWindow()->InnerRect.Min.x + 50, .MouseY = GetWindow()->InnerRect.Min.y + 100 };
    const auto draw = [&](u64 buttons, int count)
    {
        in.Buttons = buttons;
        for (int i = 0; i < count; i++)
            DrawPicture(in, window);
    };
    draw(0, 3);
    Check(!ImGui::GetCurrentContext()->NavCursorVisible && ImGui::GetCurrentContext()->HoveredId != 0, "the pointer hides the highlight");
    draw(HidNpadButton_ZL, 3);
    draw(0, 3);
    draw(HidNpadButton_L, 3);
    draw(0, 3);
    Check(clicks == 1 && others == 1, "the left joy-con clicks with zl and l");

    draw(HidNpadButton_ZL, 3);
    const float x = std::exchange(in.MouseX, 0);
    in.Mouse = MouseSide_None;
    draw(0, 5);
    Check(clicks == 1 && !ImGui::IsMouseDown(0) && !ImGui::GetIO().MouseDrawCursor, "a pointer that disappears clicks nothing");

    in.Mouse = MouseSide_Left;
    in.MouseX = x;
    in.StickL.y = -JOYSTICK_MAX;
    // it can move at the same time
    for (int i = 0; i < 30; i++)
    {
        in.MouseX += i % 2 == 0 ? 1 : -1;
        draw(0, 1);
    }
    const float scrolled = GetWindow()->Scroll.y;
    in.StickL.y = 0;
    draw(0, 3);
    Check(scrolled > 200 && GetWindow()->Scroll.y - scrolled < 50 && !ImGui::IsKeyDown(ImGuiKey_GamepadDpadDown), "its stick scrolls, and stops right away");
}

static void TestFullTexture()
{
    g_Host.Log.clear();
    bool fits = true;
    for (float size = 140; size > 130; size--)
        fits = CountMissing({ size }) == 0 && fits;
    Check(fits && g_Host.Log.empty(), "all letters are there when a large size changes");
    const int missing = CountMissing({ 20, 120, 130, 140 });
    CountMissing({ 20, 120, 130, 141 });
    const bool draws_once = g_DrawCount == 1;
    const size_t logged = g_Host.Log.find("letters are missing");
    Check(missing > 0 && logged != std::string::npos && g_Host.Log.rfind("letters are missing") == logged, "letters that don't fit don't stop it, and it logs that once");
    Check(draws_once, "it doesn't try again in each picture");
    Check(CountMissing({ 20 }) == 0, "they are back once there's enough space");
    Check(g_AllSent, "each of these pictures can be sent");
}

static size_t g_Memory, g_MaxMemory; // of imgui
static size_t g_LargestPart = SIZE_MAX; // that is free
static void* Allocate(size_t size, void*)
{
    if (size > g_LargestPart)
        return nullptr;
    void* data = malloc(size);
    g_MaxMemory = std::max(g_MaxMemory, g_Memory += malloc_usable_size(data));
    return data;
}
static void Free(void* data, void*)
{
    g_Memory -= malloc_usable_size(data);
    free(data);
}

static void TestScrollingAround()
{
    const auto list = []
    {
        ImGui::SetNextWindowSize(ImVec2(400, 300));
        ImGui::Begin("Around");
        DrawText(5);
        ImGui::BeginChild("list", ImVec2(300, 100), ImGuiChildFlags_NavFlattened);
        for (int i = 0; i < 5; i++)
            ImGui::Button(std::to_string(i).c_str(), ImVec2(100, 40));
        ImGui::EndChild();
        DrawText(20);
        ImGui::End();
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, list);
    const ImGuiWindow* window = ImGui::FindWindowByName("Around");
    ImGui::SetNavCursorVisible(false); // as after a touch
    const auto scroll = [&](int y)
    {
        for (int i = 0; i < 100; i++)
            DrawPicture({ .StickR = { 0, y } }, list);
        return window->Scroll.y;
    };
    Check(scroll(-JOYSTICK_MAX) == window->ScrollMax.y && window->ScrollMax.y > 0 && scroll(JOYSTICK_MAX) == 0, "at the end of a list, the right stick goes on with the window around it");

    const auto& windows = ImGui::GetCurrentContext()->Windows;
    const ImGuiWindow* child = *std::find_if(windows.begin(), windows.end(), [&](const ImGuiWindow* w) { return w->ParentWindow == window; });
    // at half tilt
    const auto get_move = [&](const ImGuiWindow* scrolled)
    {
        const float before = scrolled->Scroll.y;
        for (int i = 0; i < 5; i++)
            DrawPicture({ .StickR = { 0, -JOYSTICK_MAX / 2 } }, list);
        return scrolled->Scroll.y - before;
    };
    const float list_move = get_move(child);
    for (int i = 0; i < 100 && child->Scroll.y < child->ScrollMax.y; i++)
        DrawPicture({ .StickR = { 0, -JOYSTICK_MAX } }, list);
    Check(list_move > 0 && get_move(window) == list_move, "and as fast as in the list");
}

static void TestStick()
{
    const auto buttons = []
    {
        BeginWindow();
        for (int i = 0; i < 40; i++)
            ImGui::Button(std::to_string(i).c_str());
        ImGui::End();
    };
    int presses = 0;
    const auto tilt = [&](float x, float y)
    {
        DrawPicture({ .StickL = { (s32)(x * JOYSTICK_MAX), (s32)(y * JOYSTICK_MAX) } }, buttons);
        for (ImGuiKey key : { ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadDpadDown })
            presses += ImGui::IsKeyPressed(key, false);
    };
    Ui_Reopen();
    for (int i = 0; i < 20; i++)
        tilt(0, i % 2 == 0 ? -0.51f : -0.49f);
    Check(presses == 1, "a stick that rests at half tilt is one press");
    tilt(0, -0.3f);
    tilt(0, -0.45f);
    Check(presses == 1 && !ImGui::IsKeyDown(ImGuiKey_GamepadDpadDown), "it ends when the stick goes back");
    for (int i = 0; i < 20; i++)
        tilt(i % 2 == 0 ? 0.71f : 0.69f, -0.7f);
    Check(presses == 2, "and one between two directions too");
    tilt(0.9f, 0);
    tilt(-0.9f, 0);
    tilt(0, 0.9f);
    Check(presses >= 4 && ImGui::IsKeyDown(ImGuiKey_GamepadDpadUp), "but it can go on to another one");
    tilt(0, 0);
}

static void TestTaps()
{
    int taps = 0;
    const auto list = [&]
    {
        ImGui::SetNextWindowSize(ImVec2(400, 300));
        ImGui::Begin("Taps");
        for (int i = 0; i < 20; i++)
        {
            ImGui::PushID(i);
            taps += RowButton(ImVec2(300, RowHeight), true);
            DragList();
            ImGui::PopID();
        }
        ImGui::End();
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, list);
    const ImGuiWindow* window = ImGui::FindWindowByName("Taps");
    const ImVec2 pos(window->DC.CursorStartPos.x + 100, window->DC.CursorStartPos.y + RowHeight / 2); // the middle of the first row
    // returns how far the list was dragged
    const auto touch = [&](float slip)
    {
        const float y = window->Scroll.y;
        for (int i = 0; i < 10; i++)
            DrawPicture({ .Touching = i < 6, .TouchX = pos.x, .TouchY = pos.y - slip * ImMin(i, 5) / 5 }, list);
        return window->Scroll.y - y;
    };
    Check(touch(8) == 0 && taps == 1, "a finger can slip a bit in a tap on a list");
    Check(touch(40) > 20 && taps == 1, "but not when it drags the list");
}

static void TestShortcutButtons()
{
    int adds = 0, saves = 0, deletes = 0, others = 0;
    bool can_save = true;
    float natural = 0;
    const auto draw = [&]
    {
        PushTheme();
        BeginWindow();
        others += ImGui::Button("Other", ImVec2(100, 40));
        adds += Theme::ShortcutButton("Add", ImGuiKey_GamepadFaceUp);
        natural = ImGui::GetItemRectSize().x;
        ImGui::BeginDisabled(!can_save);
        saves += Theme::MainShortcutButton("Save", ImGuiKey_GamepadR1, ImVec2(110, 0));
        ImGui::EndDisabled();
        deletes += Theme::ShortcutButton("Delete", ImGuiKey_GamepadL2, ImVec2(110, 0), ImGuiInputFlags_Repeat);
        ImGui::End();
        PopTheme();
    };
    const auto press = [&](u64 button, int pictures)
    {
        for (int i = 0; i < pictures + 4; i++)
            DrawPicture({ .Buttons = i < pictures ? button : 0 }, draw);
    };
    press(0, 3);
    press(HidNpadButton_X, 60);
    press(HidNpadButton_R, 3);
    Check(adds == 1 && saves == 1 && deletes == 0 && others == 0, "a button of the controller presses the one on the screen that has it");
    can_save = false;
    press(HidNpadButton_R, 3);
    Check(saves == 1, "but not a disabled one");
    press(HidNpadButton_ZL, 60);
    Check(deletes > 3, "and it can repeat");
    const float text_only = natural;

    // a font with the console's icons, all of them look like an O
    static ImFontLoader loader = *ImFontAtlasGetFontLoaderForStbTruetype();
    static const auto find = loader.FontSrcGetGlyphIndexFromCodepoint;
    loader.FontSrcGetGlyphIndexFromCodepoint = [](ImFontAtlas* fonts, ImFontConfig* font, ImWchar c) { return c >= 0xE0E0 && c <= 0xE0F0 ? find(fonts, font, 'O') : 0; };
    ImFontConfig config;
    config.MergeMode = true;
    config.FontLoader = &loader;
    ImGui::GetIO().Fonts->AddFontDefaultVector(&config);
    press(0, 3);
    std::string icons; // a letter is loaded once it's drawn
    for (ImWchar icon = 0xE0E0; icon <= 0xE0F0; icon++)
        if (ImGui::GetFont()->GetFontBaked(ImGui::GetStyle().FontSizeBase)->IsGlyphLoaded(icon))
            icons += "abxylrLR...udlr+-"[icon - 0xE0E0];
    Check(icons == "xrL", "each shows the icon of its button");
    Check(natural >= text_only + ImGui::GetFontSize(), "and has space for it");
    can_save = true;
    press(0, 3);
    const auto count_color = [](ImU32 color) { return std::count_if(GetWindow()->DrawList->VtxBuffer.begin(), GetWindow()->DrawList->VtxBuffer.end(), [=](const ImDrawVert& vertex) { return vertex.col == color; }); };
    Check(count_color(IM_COL32(225, 235, 250, 255)) == 4 && count_color(DimColor) == 8, "the one on a blue button is lighter");
}

static void TestPressedLook()
{
    static constexpr float height = 48;
    static constexpr ImU32 held = Theme::Detail::HeldColor.Dark;
    static constexpr ImU32 danger = IM_COL32(100, 38, 38, 255), danger_hovered = IM_COL32(122, 47, 46, 255);
    int presses = 0;
    const auto rows = [&]
    {
        PushTheme();
        BeginWindow();
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        for (int i = 0; i < 20; i++)
        {
            ImGui::PushID(i);
            if (i == 0)
                Theme::FlatButton("flat", ImVec2(300, height));
            else if (i == 1)
                RowButton(ImVec2(300, height), true);
            else if (i == 2)
                presses += Theme::Button("button", ImVec2(300, height));
            else if (i == 3)
                presses += Theme::DangerButton("danger", ImVec2(300, height));
            else
                Theme::Selectable("item", false, 0, ImVec2(300, height));
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
        ImGui::End();
        PopTheme();
    };
    const auto has_color = [](std::initializer_list<ImU32> colors)
    {
        const auto& vertices = GetWindow()->DrawList->VtxBuffer;
        return std::any_of(vertices.begin(), vertices.end(), [&](const ImDrawVert& vertex) { return std::find(colors.begin(), colors.end(), vertex.col) != colors.end(); });
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, rows);
    bool is_marked = true, is_clear = true, is_gone = true;
    for (int row = 0; row < 5; row++)
    {
        ImGui::SetScrollY(GetWindow(), 0);
        DrawPicture({}, rows);
        const ImVec2 pos(GetWindow()->WorkRect.Min.x + 100, GetWindow()->WorkRect.Min.y + (row + 0.5f) * height);
        for (int i = 0; i < 12; i++)
        {
            DrawPicture({ .Touching = i < 9, .TouchX = pos.x, .TouchY = pos.y - 5 * ImMax(i - 3, 0) }, rows);
            if (i == 3)
                is_marked &= has_color({ row == 3 ? danger : held });
            else if (i == 8)
                is_clear &= GetWindow()->Scroll.y > 5 && !has_color({ held, Theme::HighlightColor, danger, danger_hovered });
        }
        is_gone &= !has_color({ held, Theme::HighlightColor });
    }
    Check(is_marked, "a row that a finger holds looks pressed");
    Check(is_clear && is_gone && presses == 0, "but not once the finger scrolls the list");
}

// a tap, or a swipe by this much
static void Touch(const std::function<void()>& draw, ImVec2 pos, ImVec2 slip = ImVec2(0, 0))
{
    for (int i = 0; i < 10; i++)
        DrawPicture({ .Touching = i < 6, .TouchX = pos.x + slip.x * ImMin(i, 5) / 5, .TouchY = pos.y + slip.y * ImMin(i, 5) / 5 }, draw);
}

static ImGuiWindow* FindWindow(const char* part)
{
    const auto& windows = ImGui::GetCurrentContext()->Windows;
    const auto window = std::find_if(windows.begin(), windows.end(), [=](const ImGuiWindow* w) { return strstr(w->Name, part) != nullptr; });
    return window != windows.end() ? *window : nullptr;
}

static ImVec2 GetItemCenter() { return ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter(); }

static void TestWindows()
{
    ImVec2 fixed, automatic, button;
    int presses = 0, scrolled_presses = 0, height = 400;
    bool is_themed = true, is_restored = true, reaches_end = true;
    const auto draw = [&]
    {
        const float before = ImGui::GetStyle().ItemSpacing.y;
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImVec2(400, height));
        Theme::BeginWindow("Fixed");
        fixed = ImGui::GetWindowSize();
        is_themed &= ImGui::GetStyle().FrameRounding == Theme::ControlRadius;
        (height == 400 ? presses : scrolled_presses) += Theme::Button("Press##1", ImVec2(-1, 100));
        button = GetItemCenter();
        reaches_end &= ImGui::GetItemRectMax().x == ImGui::GetWindowWidth() - Theme::WindowPadding - 1;
        Theme::MainButton("Press##2", ImVec2(0, 200));
        Theme::EndWindow();
        ImGui::SetNextWindowPos(ImVec2(600, 0));
        Theme::BeginWindow("Automatic");
        automatic = ImGui::GetWindowSize();
        ImGui::Dummy(ImVec2(200, 100));
        Theme::EndWindow();
        is_restored &= ImGui::GetStyle().ItemSpacing.y == before && ImGui::GetStyle().FrameRounding == 0;
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, draw);
    Check(fixed.x == 400 && fixed.y == 400 && automatic.x == 200 + 2 * Theme::WindowPadding && automatic.y > 100 && automatic.y < 200, "a window has the size it was given, or that of what is in it");
    Check(is_themed && is_restored, "only what is in it has the theme");
    Check(reaches_end, "a button can go up to its side");
    Touch(draw, button);
    Touch(draw, button, ImVec2(0, 30));
    Check(presses == 2, "a finger can slip on a button");
    height = 200;
    for (int i = 0; i < 5; i++)
        DrawPicture({}, draw);
    Touch(draw, button);
    Touch(draw, button, ImVec2(0, -30));
    Check(scrolled_presses == 1 && ImGui::FindWindowByName("Fixed")->Scroll.y > 10, "unless that scrolls the window");
}

static void TestRows()
{
    int links = 0, switches = 0, choices = 0, first = 0, second = 0, disabled = 0;
    bool is_on = false, is_row_last = true, is_control_last = true;
    float row_width = 0;
    ImVec2 link, row_switch, choice, blocked, buttons[2], single;
    const auto draw = [&]
    {
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        Theme::BeginWindow("Rows");
        const auto get_place = [](float x) { const ImVec2 pos = ImGui::GetCursorScreenPos(); return ImVec2(pos.x + x, pos.y + RowHeight / 2); };
        Theme::BeginList("list", 400, 12, 4.5f);
        link = get_place(100);
        links += Theme::RowLink({ "Link##1" });
        is_row_last &= ImGui::GetItemRectSize().x == 400 && ImGui::GetItemRectSize().y == RowHeight;
        row_switch = get_place(100);
        if (Theme::RowSwitch({ "Switch", "with a text" }, is_on, 100, [&]
        {
            row_width = ImGui::CalcItemWidth();
            first += Theme::Button("Do it", ImVec2(100, 0));
            buttons[0] = GetItemCenter();
        }))
        {
            switches++;
            is_on = !is_on;
        }
        is_row_last &= ImGui::GetItemRectSize().x < 400 - Theme::RowPadding - 100; // the highlight has space next to the button
        choice = get_place(380);
        choices += Theme::RowChoice({ "Choice" }, true);
        blocked = get_place(100);
        disabled += Theme::RowSwitch({ .Name = "Blocked", .IsDisabled = true }, true);
        for (int i = 0; i < 8; i++)
        {
            const std::string name = "Row " + std::to_string(i);
            Theme::Row({ name.c_str() }, 100, [&]
            {
                const bool pressed = Theme::Button("Do it", ImVec2(100, 0));
                if (i == 0)
                {
                    second += pressed;
                    buttons[1] = GetItemCenter();
                }
            });
            is_control_last &= ImGui::GetItemRectSize().x == 100;
        }
        Theme::EndList();
        ImGui::SetNextItemWidth(300);
        single = get_place(100);
        links += 10 * Theme::RowLink({ "Single" });
        Theme::EndWindow();
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, draw);
    Check(is_row_last && is_control_last && row_width == 100, "after a row, imgui's functions for the last item are about it");
    Touch(draw, link);
    Check(links == 1, "a row with a link can be pressed");
    Touch(draw, row_switch);
    Touch(draw, choice);
    Check(links == 1 && switches == 1 && is_on && choices == 1 && first == 0, "one with a switch, and one of several");
    Touch(draw, buttons[0]);
    Touch(draw, buttons[1]);
    Check(first == 1 && second == 1 && switches == 1, "buttons with the same label in two rows don't press each other or their row");
    Touch(draw, blocked);
    Touch(draw, single);
    Check(disabled == 0 && links == 11, "a disabled one can't be pressed, but one that isn't in a list can");
    Touch(draw, blocked, ImVec2(0, -80));
    const ImGuiWindow* list = FindWindow("Rows/list");
    Check(disabled == 0 && list->Scroll.y > 50 && list->Size.x > 400, "a finger can still scroll the list by it");
}

static void TestListSize()
{
    struct Size { float Width, Height, Window; };
    bool is_old = false;
    const auto measure = [&](int rows, int hidden_rows)
    {
        Size size = {};
        for (int i = 0; i < 5; i++)
            DrawPicture({}, [&]
            {
                ImGui::Begin("Sizes", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
                const float window = ImGui::GetWindowWidth() - 2 * ImGui::GetStyle().WindowPadding.x;
                if (is_old)
                    BeginList("rows", 300 + GetScrollbarSpace(rows + hidden_rows, 3.5f), rows, 3.5f, hidden_rows);
                else
                    Theme::BeginList("rows", 300, rows, 3.5f, hidden_rows);
                size = { ImGui::GetWindowWidth(), ImGui::GetWindowHeight(), window };
                for (int row = 0; row < rows; row++)
                {
                    ImGui::PushID(row);
                    DragArea(300);
                    ImGui::PopID();
                }
                Theme::EndList();
                ImGui::End();
            });
        return size;
    };
    const Size few = measure(3, 0), many = measure(8, 0), found = measure(2, 6);
    Check(few.Width == 300 && few.Window == 300, "a list that shows all rows is as wide as they are");
    Check(many.Width == 300 + Theme::RowPadding && many.Window == many.Width, "with a scrollbar, there is space for the highlight, and the bar is in the padding of the window");
    Check(found.Width == many.Width && found.Height == many.Height, "a search that hides rows keeps the size of the list");
    is_old = true;
    const Size old = measure(8, 0);
    const float bar = ImGui::GetStyle().ScrollbarSize;
    Check(old.Width >= 300 + Theme::RowPadding && old.Window >= old.Width + bar, "in one made for 0.10.0, the bar is part of the width");
}

// a list that scrolls, in a window that does too
static void TestNestedScrollbars()
{
    bool values[12] = {};
    const auto draw = [&]
    {
        ImGui::SetNextWindowPos(ImVec2(100, 40));
        ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, 500));
        Theme::BeginWindow("Nested");
        Theme::BeginList("inner", 300, IM_COUNTOF(values), 4.5f);
        for (int i = 0; i < IM_COUNTOF(values); i++)
            if (Theme::RowSwitch({ .Name = std::to_string(i).c_str() }, values[i]))
                values[i] = !values[i];
        Theme::EndList();
        for (int i = 0; i < 10; i++)
            Theme::Button(std::to_string(i).c_str());
        Theme::EndWindow();
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, draw);
    ImGuiWindow* window = FindWindow("Nested"), *list = FindWindow("Nested/inner");
    const float end = list->Pos.x + 300, side = window->Pos.x + window->Size.x;
    const auto reset = [&]
    {
        ImGui::SetScrollY(window, 0);
        ImGui::SetScrollY(list, 0);
        DrawPicture({}, draw);
    };

    bool is_list = true, is_window = true, is_neither = true;
    for (float x = end + 1; x < side; x++)
    {
        reset();
        Touch(draw, ImVec2(x, list->Pos.y + 30), ImVec2(0, 60));
        const bool list_scrolled = list->Scroll.y > 50, window_scrolled = window->Scroll.y > 50;
        if (x < end + 5) // imgui's own touch padding
            is_neither &= !list_scrolled && !window_scrolled;
        else if (x > end + 7 && x < side - Theme::WindowPadding)
            is_list &= list_scrolled && !window_scrolled;
        else if (x > side - Theme::WindowPadding)
            is_window &= window_scrolled && !list_scrolled;
    }
    Check(is_list && is_window, "a finger takes the scrollbar that is closer, of the list or of the window around it");
    Check(is_neither && std::none_of(values, std::end(values), [](bool value) { return value; }), "and doesn't press a row or scroll when it's next to the switches");

    // what is in the middle of a bar's width
    const auto get_color = [](const ImGuiWindow* in, float x) -> ImU32
    {
        for (const ImDrawVert& vertex : in->DrawList->VtxBuffer)
            if (fabsf(vertex.pos.x - x) <= 2 && vertex.col >> IM_COL32_A_SHIFT != 0)
                return vertex.col;
        return 0;
    };
    const float list_bar = end + Theme::RowPadding + Theme::WindowPadding / 2, window_bar = side - Theme::WindowPadding / 2;
    const auto has_colors = [&](ImU32 in_list, ImU32 in_window) { return get_color(list, list_bar) == in_list && get_color(window, window_bar) == in_window; };
    const auto press = [&](u64 button, int count)
    {
        for (int i = 0; i < 6 * count; i++)
            DrawPicture({ .Buttons = i % 6 < 3 ? button : 0 }, draw);
    };
    reset();
    press(HidNpadButton_Down, 2);
    Check(has_colors(Theme::DimColor, Theme::Detail::OutlineColor), "the bar of the list is lighter while the highlight is in it");
    press(HidNpadButton_Down, 12);
    Check(has_colors(Theme::Detail::OutlineColor, Theme::DimColor), "and that of the window once it's below the list");
    reset();
    for (int i = 0; i < 4; i++)
        DrawPicture({ .Touching = true, .TouchX = list_bar, .TouchY = list->Pos.y + 30 }, draw);
    Check(has_colors(Theme::AccentColor, Theme::Detail::OutlineColor), "one that a finger holds is blue");
    DrawPicture({}, draw);
    DrawPicture({ .Mouse = MouseSide_Right, .MouseX = window_bar, .MouseY = list->Pos.y + 30 }, draw);
    DrawPicture({ .Mouse = MouseSide_Right, .MouseX = window_bar, .MouseY = list->Pos.y + 30 }, draw);
    Check(get_color(window, window_bar) == IM_COL32_WHITE, "and white below the mouse");
    // the stick scrolls what is below the mouse
    for (int i = 0; i < 20; i++)
        DrawPicture({ .StickR = { 0, -JOYSTICK_MAX }, .Mouse = MouseSide_Right, .MouseX = list_bar, .MouseY = list->Pos.y + 30 }, draw);
    Check(list->Scroll.y > 20, "where the stick scrolls it");
}

static void TestDragWindow()
{
    int lines = 40;
    const auto draw = [&]
    {
        ImGui::SetNextWindowPos(ImVec2(500, 100), ImGuiCond_Once);
        ImGui::SetNextWindowSize(ImVec2(400, 300));
        Theme::BeginWindow("Text");
        DrawText(lines);
        Theme::EndWindow();
        ImGui::SetNextWindowPos(ImVec2(0, 100), ImGuiCond_Once);
        ImGui::SetNextWindowSize(ImVec2(400, 300));
        Theme::BeginWindow("Frame");
        ImGui::BeginChild("wide", ImVec2(0, 0), ImGuiChildFlags_FrameStyle, ImGuiWindowFlags_HorizontalScrollbar);
        DrawText(40);
        ImGui::Dummy(ImVec2(1000, 1));
        Theme::DragWindow();
        ImGui::EndChild();
        Theme::EndWindow();
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, draw);
    ImGuiWindow* window = FindWindow("Text"), *wide = FindWindow("Frame/wide");
    const ImVec2 pos = window->Pos, wide_pos = wide->Pos;
    Touch(draw, window->InnerRect.GetCenter(), ImVec2(0, -100));
    Touch(draw, wide->InnerRect.GetCenter(), ImVec2(-80, -100));
    Check(window->Scroll.y > 60 && window->Scroll.y <= 100, "a finger scrolls a window by its text");
    Check(wide->Scroll.y > 60 && wide->Scroll.x > 50, "and a list of text, also to the side");
    Check(window->Pos.x == pos.x && window->Pos.y == pos.y && wide->Pos.x == wide_pos.x && wide->Pos.y == wide_pos.y, "without moving the window");
    lines = 2;
    for (int i = 0; i < 3; i++)
        DrawPicture({}, draw);
    Touch(draw, window->InnerRect.GetCenter(), ImVec2(50, 0));
    Check(window->Pos.x > pos.x + 30, "one with nothing to scroll is moved, like imgui's own");
}

static void TestChoiceAlignment()
{
    int choice = 0;
    const auto field = [&]
    {
        ImGui::SetNextWindowPos(ImVec2(100, 100));
        Theme::BeginWindow("Aligned");
        ImGui::SetNextItemWidth(300);
        Theme::Choice("##same", &choice, { "Same", "Same", "Same" });
        ImGui::Dummy(ImVec2(300, 200));
        Theme::EndWindow();
    };
    // the first and last of what is white: the text of the field, and of the entries that aren't chosen
    const auto get_text = [](const ImGuiWindow* window, float min_y, float max_y)
    {
        ImVec2 ends(FLT_MAX, 0);
        for (const ImDrawVert& vertex : window->DrawList->VtxBuffer)
            if (vertex.col == IM_COL32_WHITE && vertex.pos.y > min_y && vertex.pos.y < max_y)
                ends = ImVec2(ImMin(ends.x, vertex.pos.x), ImMax(ends.y, vertex.pos.x));
        return ends;
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, field);
    const ImGuiWindow* window = FindWindow("Aligned");
    const ImVec2 pos(window->WorkRect.Min.x, window->InnerRect.Min.y + Theme::Detail::TitleSpace);
    Touch(field, ImVec2(pos.x + 50, pos.y + 20));
    const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
    const ImVec2 closed = get_text(window, pos.y, pos.y + 40), open = popups.Size == 1 ? get_text(popups[0].Window, 0, FLT_MAX) : ImVec2();
    Check(closed.x > pos.x && closed.x == open.x && closed.y == open.y, "the entries of a choice are in line with the text of its field");
    if (popups.Size != 1)
        return;
    const ImGuiWindow* list = popups[0].Window;
    Check(list->Pos.y > pos.y + ControlHeight, "the popup clears the open field");
    const auto focus = [&](u64 button)
    {
        for (int i = 0; i < 6; i++)
            DrawPicture({ .Buttons = i < 2 ? button : 0 }, field);
        ImRect ring(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
        for (const ImDrawVert& vertex : list->DrawList->VtxBuffer)
            if (vertex.col == Theme::HighlightColor)
                ring.Add(vertex.pos);
        return ring;
    };
    const ImRect first = focus(HidNpadButton_Down);
    const ImRect last = focus(HidNpadButton_Up);
    ImRect inside = list->Rect();
    inside.Expand(-4);
    Check(first.GetWidth() > 0 && last.Min.y > first.Max.y && last.GetWidth() > 0 && inside.Contains(first) && inside.Contains(last),
          "the focus ring leaves space inside the popup border at both ends");
}

// relative luminance of an opaque sRGB color
static float Luminance(ImU32 color)
{
    const auto linear = [](float x) { return x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f); };
    const ImVec4 rgb = ImGui::ColorConvertU32ToFloat4(color);
    return 0.2126f * linear(rgb.x) + 0.7152f * linear(rgb.y) + 0.0722f * linear(rgb.z);
}

static void TestThemes()
{
    bool readable = true, distinct = true;
    static constexpr ImU32 legacy_error = ErrorColor;
    ImU32 hud = 0, text = 0, own = 0, after = 0, legacy = 0;
    ImU32 bar = 0, selected = 0, stripe = 0, outside = 0;
    const auto draw = [&]
    {
        Theme::BeginHud("Hud", 0, 0);
        hud = Theme::GoodColor;
        Theme::EndHud();
        PushTheme();
        legacy = ImGui::GetColorU32(ImGuiCol_Text);
        PopTheme();
        Theme::BeginWindow("Themed");
        bar = ImGui::GetColorU32(ImGuiCol_MenuBarBg);
        selected = ImGui::GetColorU32(ImGuiCol_TabSelected);
        stripe = ImGui::GetColorU32(ImGuiCol_TableRowBgAlt);
        text = ImGui::GetColorU32(ImGuiCol_Text);
        own = Theme::GoodColor;
        distinct &= ImGui::GetColorU32(ImGuiCol_FrameBg) != bar && Theme::EditedColor != Theme::AccentColor;
        for (ImU32 label : { Theme::TextColor, Theme::DimColor, Theme::AccentColor, Theme::EditedColor, Theme::GoodColor, Theme::BusyColor, Theme::ErrorColor })
            for (ImGuiCol background : { ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive })
            {
                const float a = Luminance(label), b = Luminance(ImGui::GetColorU32(background));
                readable &= (ImMax(a, b) + 0.05f) / (ImMin(a, b) + 0.05f) >= 4.5f;
            }
        Theme::Footer([] { Theme::Button("Reset"); });
        Theme::EndWindow();
        after = Theme::GoodColor;
        outside = ImGui::GetColorU32(ImGuiCol_MenuBarBg);
    };
    const auto has_outline = [](ImU32 color) { return FindWindow("Themed")->DrawList->VtxBuffer.back().col == color; };
    DrawPicture({}, draw);
    DrawPicture({}, draw);
    Check(text == Theme::TextColor.Dark && own == Theme::GoodColor.Dark, "menus are dark");
    Check(has_outline(Theme::Detail::EdgeColor.Dark), "with an outline on top of the footer");
    const ImU32 original = outside;
    g_LightTheme = true;
    DrawPicture({}, draw);
    Check(text == Theme::TextColor.Light && own == Theme::GoodColor.Light && has_outline(Theme::Detail::EdgeColor.Light), "and light when the console is");
    Check(hud == Theme::GoodColor.Dark && after == Theme::GoodColor.Dark, "but not what is outside of them, like the hud");
    Check(legacy == Theme::TextColor.Dark && legacy_error == Theme::ErrorColor.Dark, "a plugin using the old dark palette keeps its dark theme");
    Check(bar == Theme::Detail::PanelColor.Light && selected == Theme::HighlightColor.Light && stripe == Theme::Detail::PanelColor.Light,
          "the menu bar, selected tab and striped rows use light backgrounds");
    Check(distinct, "fields stand apart from panels and edits from focus in both themes");
    Check(readable, "labels keep at least 4.5:1 contrast on highlighted and pressed rows in both themes");
    Check(outside == original, "the original menu bar color is restored after the window");
    g_LightTheme = false;
}

static void TestLongChoices()
{
    static constexpr int count = 12;
    int choice = 0, changes = 0;
    const auto field = [&]
    {
        PushTheme();
        BeginWindow();
        ImGui::SetNextItemWidth(200);
        changes += Theme::Choice("##choice", &choice, count, [](int i) { return i % 2 ? "Odd" : "Even"; });
        DrawText(40);
        ImGui::End();
        PopTheme();
    };
    // from there, up by this much
    const auto touch = [&](ImVec2 pos, float distance)
    {
        for (int i = 0; i < 15; i++)
            DrawPicture({ .Touching = i < 11, .TouchX = pos.x, .TouchY = pos.y - distance * ImMin(i, 10) / 10 }, field);
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, field);
    ImGui::SetScrollY(GetWindow(), 10);
    DrawPicture({}, field);
    touch(ImVec2(GetWindow()->WorkRect.Min.x + 20, GetWindow()->InnerRect.Min.y + 20), 0);
    const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
    Check(popups.Size == 1, "a tap opens a long choice");
    if (popups.Size != 1)
        return;
    const ImGuiWindow* list = popups[0].Window;
    Check(list->Size.x == 232, "its scrollbar doesn't make it wider than a short one");
    const float max = list->ScrollMax.y, behind = GetWindow()->Scroll.y;
    const ImVec2 middle = list->InnerRect.GetCenter();
    touch(middle, 60);
    Check(max > 100 && list->Scroll.y > 40 && list->Scroll.y < 70, "a finger scrolls the entries of a long choice");
    touch(middle, 150);
    touch(middle, 150);
    Check(list->Scroll.y == max && behind > 0 && GetWindow()->Scroll.y == behind, "at their end, the window behind them stays where it is");
    Check(popups.Size == 1 && choice == 0 && changes == 0, "and none of this chooses an entry");
    touch(ImVec2(middle.x, list->InnerRect.Max.y - ControlHeight / 2), 0);
    Check(popups.Size == 0 && choice == count - 1 && changes == 1, "a tap then chooses the last one");
}

static void TestSettings()
{
    int changes = 0, strength_changes = 0, layout_changes = 0, switch_changes = 0;
    float strength = 0, volume = 0;
    int choice = 0, layout = 0;
    bool released = false, shown = false;
    u32 frozen = 0;
    int attempts = 0, checks = 0, resets[2] = {};
    bool checked = false, strength_released = false;
    ImVec2 slider, field, layouts, show, freeze, check, reset;
    const auto setting = [&]
    {
        PushTheme();
        BeginWindow("Setting");
        changes += BeginSetting("Label", 300, ControlHeight);
        ImGui::Button("##button", ImVec2(ControlHeight, ControlHeight));
        Theme::Settings rows(440);
        strength_changes += rows.Slider("Strength", &strength, 0, 1, "%.2f");
        strength_released |= ImGui::IsItemDeactivatedAfterEdit();
        layouts = ImGui::GetCursorPos();
        layout_changes += rows.Choice("Layout", &layout, { "Panel", "Bar" });
        show = ImGui::GetCursorPos();
        switch_changes += rows.Switch("Show", &shown);
        slider = ImGui::GetCursorPos();
        ImGui::SetNextItemWidth(200);
        ThemeSlider("Volume", &volume, 0, 100, "%.0f%%");
        released |= ImGui::IsItemDeactivatedAfterEdit();
        field = ImGui::GetCursorPos();
        ImGui::SetNextItemWidth(140);
        ThemeCombo("Units", &choice, 2, [](int i) { return i ? "Frames" : "Time"; });
        freeze = ImGui::GetCursorPos();
        if (Theme::Switch("##freeze", frozen, 64) && ++attempts == 2)
            frozen = 1;
        check = ImGui::GetCursorPos();
        Theme::Settings more(440);
        if (more.Switch("Check##daily", checked, "Once a day") && ++checks == 2)
            checked = true;
        reset = ImGui::GetCursorPos();
        for (const int i : { 0, 1 })
            more.Controls(i == 0 ? "Position" : "Size", 90, [&] { resets[i] += Theme::Button("Reset", ImVec2(90, 0)); });
        ImGui::End();
        PopTheme();
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, setting);
    const ImGuiWindow* settings = ImGui::FindWindowByName("Setting");
    const ImVec2 label = settings->WorkRect.Min;
    const auto press = [&](float x, float y, float step)
    {
        for (int i = 0; i < 10; i++)
            DrawPicture({ .Touching = i < 6, .TouchX = label.x + x + step * ImMin(i, 5), .TouchY = label.y + y }, setting);
    };
    press(20, ControlHeight / 2, 10);
    Check(changes == 0, "dragging over a setting label does nothing");
    press(20, ControlHeight / 2, 0);
    Check(changes == 1, "a tap on the same label still works");
    press(264, 72, 0);
    Check(strength > 0.49f && strength < 0.51f, "the middle of the strength slider gives half strength");

    press(264, 72, 0);
    Check(strength_changes == 1, "holding and tapping the same slider position reports just one change");
    Check(strength_released, "imgui says when a finger let go of a slider that changed");

    const float top = label.y - settings->Pos.y;
    press(20, show.y - top + Theme::Settings::Height / 2, 0);
    Check(shown && switch_changes == 1, "a tap on the switch label changes it once");
    const auto choose_second = [&](float y)
    {
        press(20, y, 0);
        if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
            return false;
        const ImGuiWindow* popup = ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
        press(popup->WorkRect.Min.x - label.x + 20, popup->WorkRect.Min.y - label.y + ControlHeight * 1.5f, 0);
        return !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
    };
    const float layout_y = layouts.y - top + Theme::Settings::Height / 2;
    const auto tap_again = [&](float y)
    {
        press(20, y, 0);
        if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
            return false;
        const ImVec2 pos(label.x + 20, label.y + y);
        // only the ring has this color
        const auto has_ring = [&]
        {
            for (const ImDrawVert& v : settings->DrawList->VtxBuffer)
                if (v.col == Theme::Detail::FocusColor && v.pos.x < pos.x && fabsf(v.pos.y - pos.y) < Theme::Settings::Height / 2 + 4)
                    return true;
            return false;
        };
        bool flashed = false;
        for (int i = 0; i < 10; i++)
        {
            DrawPicture({ .Touching = i < 6, .TouchX = pos.x, .TouchY = pos.y }, setting);
            flashed |= has_ring();
        }
        for (int i = 0; i < 3; i++)
            DrawPicture({ .Mouse = MouseSide_Right, .MouseX = pos.x, .MouseY = pos.y }, setting);
        return !flashed && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) && has_ring();
    };
    Check(tap_again(layout_y) && layout_changes == 0, "tapping an open choice row closes it without a flash and the mouse still highlights it");
    Check(choose_second(layout_y) && layout == 1 && layout_changes == 1, "a choice reports the new selection once");
    Check(choose_second(layout_y) && layout_changes == 1, "selecting the current choice closes the list without a change");

    press(100, slider.y - top + ControlHeight / 2, 0);
    Check(released && volume > 49 && volume < 51, "a standalone slider keeps its width and reports the end of an edit");
    press(20, field.y - top + ControlHeight / 2, 10);
    Check(!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup), "a drag over a compact choice doesn't open it");
    Check(tap_again(field.y - top + ControlHeight / 2) && choice == 0, "a compact choice also closes without a flash");
    Check(choose_second(field.y - top + ControlHeight / 2) && choice == 1, "a tap opens the compact choice and another chooses the second entry");

    press(20, freeze.y - top + ControlHeight / 2, 0);
    Check(attempts == 1 && frozen == 0, "a switch that isn't given a pointer only says that it was pressed");
    press(60, freeze.y - top + ControlHeight / 2, 0);
    Check(attempts == 2 && frozen == 1, "all of its width can be touched");
    press(20, check.y - top + RowHeight - 8, 0);
    press(20, check.y - top + RowHeight - 8, 0);
    Check(checks == 2 && checked, "a switch with a hint can be tapped there too");
    Check(reset.y - check.y == RowHeight + 8, "there is space between the rows and what comes after them");
    press(400, reset.y - top + Theme::Settings::Height * 1.5f, 0);
    Check(resets[0] == 0 && resets[1] == 1, "two rows can have a button with the same label");
}

// as a slider does it
static void TestNarrowSliders()
{
    static constexpr float width = 480;
    static constexpr const char* steps[] = { "Off", "Every minute", "On" };
    static constexpr const char* name = "Disconnect when idle";
    int percent = 50, minutes = 30, step = 1, longest = 50, changes = 0;
    const auto draw = [&]
    {
        ImGui::SetNextWindowSize(ImVec2(540, 300));
        ImGui::Begin("Sliders");
        Theme::Settings rows(width);
        changes += rows.Slider("Short", &percent, 0, 100, "%d%%");
        changes += rows.Slider(name, &minutes, 0, 60, "%d minutes");
        changes += rows.Slider("Steps", &step, 0, 2, [](int i) { return steps[i]; });
        changes += rows.Slider("A name that is longer than the whole row", &longest, 0, 100, "%d%%");
        ImGui::End();
    };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, draw);
    const ImVec2 start = ImGui::FindWindowByName("Sliders")->WorkRect.Min;
    const auto tap = [&](int row, float x)
    {
        for (int i = 0; i < 6; i++)
            DrawPicture({ .Touching = i < 3, .TouchX = start.x + x, .TouchY = start.y + (row + 0.5f) * Theme::Settings::Height }, draw);
    };
    // it takes up exactly this part of its row, and gets to both ends
    const auto check = [&](int row, int& value, int max, float left, float right)
    {
        const int before = value;
        tap(row, left - 8);
        tap(row, right + 8);
        const bool stays = value == before;
        tap(row, left + 4);
        const bool is_min = value == 0;
        tap(row, right - 4);
        return stays && is_min && value == max;
    };
    const auto get_width = [](const char* text) { return ImGui::CalcTextSize(text).x + Gap; };
    using Theme::Settings;
    const float short_end = width - Settings::NumberWidth, long_end = width - get_width("60 minutes"), step_end = width - get_width(steps[1]);
    Check(check(0, percent, 100, short_end - Settings::TrackWidth, short_end), "a slider keeps its width next to a short name");
    Check(get_width(name) > long_end - Settings::TrackWidth && check(1, minutes, 60, get_width(name), long_end), "and gets shorter if its name and number need the space");
    Check(check(2, step, 2, step_end - Settings::TrackWidth, step_end), "it also leaves space for a step in the middle that has the longest text");
    Check(check(3, longest, 100, short_end - Settings::MinTrackWidth, short_end), "a finger can still use it if the name is too long");

    // a controller, on the short one
    ImGui::FocusWindow(ImGui::FindWindowByName("Sliders"));
    const auto press = [&](u64 button)
    {
        for (int i = 0; i < 6; i++)
            DrawPicture({ .Buttons = i < 2 ? button : 0 }, draw);
    };
    for (int i = 0; i < 5; i++)
        press(HidNpadButton_Up);
    press(HidNpadButton_Down);
    changes = 0;
    press(HidNpadButton_A);
    press(HidNpadButton_Right);
    const bool stays = minutes == 60 && changes == 0;
    press(HidNpadButton_Left);
    Check(stays && minutes < 60 && changes == 1 && percent == 100, "a controller changes the short one, and not past its end");
    press(HidNpadButton_A);
    press(HidNpadButton_Down);
    press(HidNpadButton_A);
    press(HidNpadButton_Left);
    Check(step == 1 && changes == 2, "and goes on to the next row");
    press(HidNpadButton_A);
}

// what closes a list or lets go of a slider does nothing else
static void TestClosing()
{
    static constexpr const char* layouts[] = { "Panel", "Bar" };
    int layout = 0, size = 50, presses = 0, backs = 0;
    bool was_hovered = false;
    ImVec2 choice, button;
    const auto draw = [&]
    {
        ImGui::SetNextWindowPos(ImVec2(100, 100));
        Theme::BeginWindow("Closing");
        backs += Theme::Page({ "Page" }, 480, [&]
        {
            Theme::Settings rows(480);
            rows.Choice("Layout", &layout, layouts);
            choice = GetItemCenter();
            rows.Slider("Size", &size, 0, 100);
            presses += ImGui::Button("Button", ImVec2(200, 0));
            button = GetItemCenter();
            was_hovered |= ImGui::IsItemHovered();
        });
        Theme::EndWindow();
    };
    const auto is_open = [] { return ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup); };
    for (int i = 0; i < 5; i++)
        DrawPicture({}, draw);

    Touch(draw, choice);
    const bool was_open = is_open();
    was_hovered = false;
    Touch(draw, button);
    Check(was_open && !is_open() && presses == 0 && !was_hovered, "a tap on a button closes an open list, without a flash of the button");
    Touch(draw, button);
    Check(presses == 1 && was_hovered, "and the next one presses it");

    const auto press = [&](u64 buttons)
    {
        for (int i = 0; i < 6; i++)
            DrawPicture({ .Buttons = i < 2 ? buttons : 0 }, draw);
    };
    Touch(draw, choice);
    const bool opened = is_open();
    press(HidNpadButton_B);
    Check(opened && !is_open() && backs == 0, "b closes an open list, but not the page");
    press(HidNpadButton_Down); // only shows the highlight again
    press(HidNpadButton_Down);
    press(HidNpadButton_A);
    const bool was_held = ImGui::IsAnyItemActive();
    press(HidNpadButton_B);
    Check(was_held && !ImGui::IsAnyItemActive() && backs == 0, "it also lets go of a slider");
    press(HidNpadButton_B);
    Check(backs == 1, "then it goes back");
}

static void TestManySizes()
{
    const size_t before = g_MaxMemory = g_Memory;
    for (int size = 12; size < 52; size++)
        DrawPicture({}, [&]
        {
            ImGui::PushFont(nullptr, (float)size);
            ImGui::TextUnformatted("\uE0E0");
            ImGui::PopFont();
        });
    Check(g_MaxMemory - before < 0x300000, "old sizes of the font don't fill the memory");
}

static void DrawLargeHud()
{
    for (int i = 0; i < g_RectCount; i++)
        ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(0, 0), ImVec2(10, 10), IM_COL32_WHITE);
}

static void TestLargePictures()
{
    g_Host.Log.clear();
    size_t sizes[3] = {};
    bool same = true, works = false;
    g_Host.Requests = 0;
    g_Overlay.StopRequested = false;
    g_Host.Next = [&](int count, DrawRequest* out)
    {
        static constexpr int rects[] = { 10, 1500, 1800, 10000, 10000, 10 };
        out->Status.Height = 1080;
        out->Hud = true;
        if (count >= 1 && count <= 3)
            sizes[count - 1] = g_Host.MemorySize;
        if (count < 6)
            same &= g_Host.PictureError == nullptr && (g_Host.Done.PictureSize != 0) == (count >= 1 && count <= 3) &&
                (g_Host.Done.Problem == LinkProblem_TooLarge) == (count >= 4);
        if (count == 6)
            works = g_Host.Done.PictureSize != 0;
        if (count < 6)
            g_RectCount = rects[count];
        else
            Overlay_Stop();
        return 0u;
    };
    const Result rc = Overlay_Run({ .Name = "large", .OnDrawHud = DrawLargeHud });
    Check(sizes[0] == LinkFirstMemorySize && sizes[1] == 4 * LinkFirstMemorySize && sizes[2] == sizes[1], "it shares more memory when a picture needs it, and keeps that");
    const size_t logged = g_Host.Log.find("there is too much");
    Check(same && works && logged != std::string::npos && g_Host.Log.rfind("there is too much") == logged, "one that is still too large isn't sent, the overlay knows why, and it logs that once");
    Check(R_SUCCEEDED(rc) && g_Host.OpenMemory == 0, "it leaves no memory shared");
}

static void TestNoMemory()
{
    g_Host.Log.clear();
    g_Host.Requests = g_Menus = 0;
    g_MenusAtOpen.clear();
    g_StopNow = false;
    g_Overlay.StopRequested = false;
    bool refused = true, opened = false, stays = false;
    g_Host.Next = [&](int count, DrawRequest* out)
    {
        out->Status.Height = 1080;
        out->Menu = true;
        out->Opened = count == 0;
        if (count == 1 || count == 2)
            refused &= g_Host.Done.Problem == LinkProblem_NoMemory && g_Host.Done.PictureSize == 0 && g_Menus == 0;
        if (count == 3)
            opened = g_Host.Done.Problem == LinkProblem_None && g_Host.Done.PictureSize != 0 && g_MenusAtOpen.size() == 1;
        if (count == 4)
            stays = g_Host.Done.Problem == LinkProblem_None && g_Menus == 2 && g_MenusAtOpen.size() == 1;
        g_HasRoom = count == 2;
        if (count == 4)
            Overlay_Stop();
        return 0u;
    };
    (void)Overlay_Run({ .Name = "no memory", .OnDrawMenu = DrawMenu, .OnOpenMenu = OpenMenu });
    const size_t logged = g_Host.Log.find("there isn't enough memory");
    Check(refused && logged != std::string::npos && g_Host.Log.rfind("there isn't enough memory") == logged, "without enough memory the menu doesn't open, and it logs that once");

    bool hud = false;
    g_Host.Requests = g_Huds = 0;
    g_Overlay.StopRequested = false;
    g_Host.Next = [&](int count, DrawRequest* out)
    {
        out->Status.Height = 1080;
        out->Hud = true;
        out->Menu = out->Opened = count == 1;
        g_HasRoom = false;
        if (count == 3)
        {
            hud = g_Huds == 2 && g_Host.Done.PictureSize != 0;
            Overlay_Stop();
        }
        return 0u;
    };
    (void)Overlay_Run({ .Name = "no memory", .OnDrawMenu = DrawMenu, .OnDrawHud = DrawHud });
    g_HasRoom = true;
    Check(opened, "it opens once there is enough");
    Check(hud, "a hud goes on after a menu that can't open");
    Check(stays, "and stays open when another plugin takes the rest");

    bool told = true, shown = false;
    g_Host.Requests = g_RectCount = 0;
    g_MenusAtOpen.clear();
    g_Overlay.StopRequested = false;
    g_Host.Next = [&](int count, DrawRequest* out)
    {
        out->Status.Height = 1080;
        out->Menu = true;
        out->Opened = count == 0;
        if (count == 1)
            told &= g_Host.Done.Problem == LinkProblem_None && g_Host.Done.PictureSize != 0;
        if (count == 2 || count == 3)
            told &= g_Host.Done.Problem == LinkProblem_NoMemory && g_Host.Done.PictureSize == 0;
        if (count == 4)
        {
            shown = g_Host.Done.Problem == LinkProblem_None && g_Host.Done.PictureSize != 0 && g_MenusAtOpen.size() == 1;
            Overlay_Stop();
        }
        g_RectCount = count == 0 ? 10 : 1500;
        g_CanShareMore = count == 3;
        return 0u;
    };
    (void)Overlay_Run({ .Name = "no memory", .OnDrawMenu = DrawLargeHud, .OnOpenMenu = OpenMenu });
    g_CanShareMore = true;
    Check(told, "it says so too if an open menu gets too large for what is left");
    Check(shown, "and shows the menu again once there is enough, without opening it again");
}

static std::vector<ImTextureData*> g_Images;

static ImTextureData* CreateImage(int width, int height)
{
    std::vector<u32> pixels(width * height);
    for (size_t i = 0; i < pixels.size(); i++)
        pixels[i] = (u32)i * 0x01010101 + g_Images.size();
    ImTextureData* image = Overlay_CreateImage(pixels.data(), width, height);
    if (image != nullptr)
        g_Images.push_back(image);
    return image;
}

static void DestroyImages()
{
    for (ImTextureData* image : g_Images)
        Overlay_DestroyImage(image);
    g_Images.clear();
}

static bool g_TurnsPage;

static void DrawImages()
{
    // while the old ones are still being sent
    if (std::exchange(g_TurnsPage, false))
    {
        DestroyImages();
        CreateImage(512, 512);
        CreateImage(512, 512);
    }
    ImGui::GetForegroundDrawList()->AddText(ImVec2(10, 50), IM_COL32_WHITE, "menu");
    for (ImTextureData* image : g_Images)
        ImGui::GetForegroundDrawList()->AddImage(image->GetTexRef(), ImVec2(10, 10), ImVec2(20, 20));
}

// that the overlay has and shows
static int CountImages()
{
    int count = 0;
    for (int i = 0; i < g_Host.Picture.GetScene().Count; i++)
    {
        const RasterTexture& tex = g_Host.Picture.GetScene().Batches[i].Tex;
        count += tex.IsImage && std::any_of(g_Images.begin(), g_Images.end(), [&](const ImTextureData* image)
        {
            return tex.Width == image->Width && tex.Height == image->Height && memcmp(tex.Pixels, image->Pixels, image->GetSizeInBytes()) == 0;
        });
    }
    return count;
}

// the plugin has no imgui context yet, as in OnStart
static void TestImages()
{
    g_Host.Log.clear();
    const bool works = ImGui::GetCurrentContext() == nullptr && CreateImage(20, 10) != nullptr;
    Check(works && ImGui::GetCurrentContext() != nullptr, "an image can be created before anything is drawn");
    Check(CreateImage(1, 20) == nullptr && CreateImage(20, 1025) == nullptr && CreateImage(513, 512) == nullptr && g_Host.Log.find("513x512") != std::string::npos, "one that is too small or large isn't created, and the log says why");
    g_HasRoom = false;
    Check(CreateImage(20, 10) == nullptr, "or if there's no memory for it");
    g_HasRoom = true;
    g_LargestPart = 100000;
    Check(CreateImage(200, 200) == nullptr, "or only in several parts");
    g_LargestPart = SIZE_MAX;
    Check(CreateImage(512, 512) != nullptr && CreateImage(512, 512) == nullptr, "all together can't have more than 2 MB");
    while (g_Images.size() < 32 && CreateImage(8, 8) != nullptr) {}
    Check(g_Images.size() == 32 && CreateImage(8, 8) == nullptr, "and there can't be more than 32");
    DestroyImages();
    Check(CreateImage(512, 512) != nullptr && CreateImage(512, 512) != nullptr, "destroyed ones don't count");
    DestroyImages();
    Images_FreeDestroyed();

    bool arrives = false, again = false, gone = false, waits = false, comes = false, freed = false;
    size_t before = 0, shared = 0;
    int waited = 0;
    g_Host.Requests = 0;
    g_Overlay.StopRequested = false;
    g_Host.Next = [&](int count, DrawRequest* out)
    {
        out->Status.Height = 1080;
        out->Menu = true;
        const bool is_fine = g_Host.PictureError == nullptr && g_Host.Done.PictureSize != 0 && g_Host.Done.Problem == LinkProblem_None;
        // the images need a few pictures
        if ((count == 2 || count == 4) && is_fine && CountImages() < 2 && waited++ < 20)
        {
            g_Host.Requests--;
            return 0u;
        }
        if (count == 6 && is_fine && CountImages() == 0 && waited++ < 40)
        {
            g_Host.Requests--;
            return 0u;
        }
        switch (count)
        {
        case 0:
            out->Opened = true;
            break;
        case 1:
            before = g_Memory;
            CreateImage(40, 30);
            CreateImage(300, 200);
            break;
        case 2:
            arrives = is_fine && CountImages() == 2;
            return HostGone;
        case 4:
            again = is_fine && CountImages() == 2;
            DestroyImages();
            // as when the menu opens again
            CreateImage(512, 512);
            shared = g_Host.MemorySize;
            g_CanShareMore = false;
            break;
        case 5:
            waits = is_fine && g_Host.Picture.GetScene().Count > 0 && CountImages() == 0;
            break;
        case 6:
            comes = is_fine && CountImages() == 1 && g_Host.MemorySize == shared;
            g_CanShareMore = true;
            DestroyImages();
            break;
        case 8:
            gone = is_fine && g_Host.Picture.GetScene().Count > 0 && CountImages() == 0;
            freed = g_Memory < before + 0x10000;
            Overlay_Stop();
        }
        return 0u;
    };
    (void)Overlay_Run({ .Name = "images", .OnDrawMenu = DrawImages });
    Check(arrives, "the overlay gets the images");
    Check(again, "and gets them again after the connection was lost");
    Check(waits, "until all of a large image was sent, everything else is shown");
    Check(comes, "it doesn't need more memory to share");
    Check(gone && freed, "after it's destroyed, its memory is free");

    bool turned = false, kept = false, left = false, quiet = false, asks = true, was_missing = false;
    g_Host.Requests = waited = 0;
    g_Overlay.StopRequested = false;
    g_Host.Next = [&](int count, DrawRequest* out)
    {
        out->Status.Height = 1080;
        out->Menu = count < 5;
        switch (count)
        {
        case 0:
            out->Opened = true;
            CreateImage(512, 512);
            CreateImage(512, 512);
            break;
        case 3:
            g_TurnsPage = CountImages() == 0;
            break;
        case 4:
            turned = g_Images.size() == 2;
            asks &= g_Host.Done.HasMoreImages == (CountImages() < 2);
            if (CountImages() < 2 && waited++ < 60)
                g_Host.Requests--;
            else if (!was_missing)
            {
                was_missing = true;
                out->MissingImage = PictureImageBit | (g_Images[0]->UniqueID + 1);
                g_Host.Requests--;
                waited = 0;
            }
            else
                kept = waited > 0 && CountImages() == 2 && g_Host.PictureError == nullptr;
            break;
        case 5: // the menu was closed
            DestroyImages();
            break;
        case 6:
        {
            struct { PictureHeader Header; PictureTexture Textures[2]; } sent;
            left = g_Host.Done.PictureSize == sizeof(sent) && g_Host.PictureError == nullptr;
            memcpy(&sent, g_Host.Memory, sizeof(sent));
            left &= sent.Header.TextureCount == 2 && sent.Textures[0].Width == 0 && sent.Textures[1].Width == 0 && sent.Textures[0].Id != sent.Textures[1].Id;
            break;
        }
        case 7:
            quiet = g_Host.Done.PictureSize == 0;
            Overlay_Stop();
        }
        return 0u;
    };
    (void)Overlay_Run({ .Name = "images", .OnDrawMenu = DrawImages });
    Check(turned && kept, "large images can be replaced while they are being sent, and are sent again if the overlay misses one");
    Check(asks, "it asks for another picture until all of them are sent");
    Check(left && quiet, "the overlay doesn't keep them after the menu was closed");
}

static int g_ImageHuds;
static void DrawNewImageHud()
{
    g_ImageHuds++;
    DestroyImages();
    CreateImage(512, 256);
    DrawImages();
}

static void TestImageHud()
{
    int shown = 0, pictures = 0;
    bool is_fine = true;
    g_ImageHuds = g_Host.Requests = 0;
    g_Overlay.StopRequested = false;
    g_Host.Next = [&](int count, DrawRequest* out)
    {
        out->Status.Height = 1080;
        out->Hud = true;
        out->Opened = count == 0;
        if (count > 0)
        {
            is_fine &= g_Host.PictureError == nullptr && g_Host.Done.PictureSize != 0;
            pictures += g_Host.Done.HasMoreImages;
            // each one is complete before the next one is drawn
            if (!g_Host.Done.HasMoreImages)
                shown += CountImages();
        }
        // it still draws the one that it was just asked for
        if (g_ImageHuds == 3 && !g_Host.Done.HasMoreImages)
            Overlay_Stop();
        return 0u;
    };
    (void)Overlay_Run({ .Name = "image hud", .OnDrawHud = DrawNewImageHud });
    Check(is_fine && pictures > 3 && shown == 3 && g_ImageHuds == 4, "a hud that makes a new image each time is only drawn again once that is complete");
    DestroyImages();
}

static int g_FullMenuRects;
static size_t g_FullMenuSize; // of its first picture, without images
static void DrawFullMenu()
{
    for (int i = 0; i < g_FullMenuRects; i++)
        ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(10, 10), ImVec2(11, 11), IM_COL32_WHITE);
    DrawImages();
}

// if it can share 256 KB, after the 128 KB that it has at first
static bool OpenFullMenu(bool has_image)
{
    bool opens = false;
    if (has_image)
        CreateImage(512, 512);
    g_LargestShare = 0x40000;
    g_Host.Requests = 0;
    g_Overlay.StopRequested = false;
    g_Host.Next = [&](int count, DrawRequest* out)
    {
        out->Status.Height = 1080;
        out->Menu = true;
        out->Opened = count == 0;
        if (count == 1)
        {
            g_FullMenuSize = has_image ? g_FullMenuSize : g_Host.Done.PictureSize;
            opens = g_Host.Done.Problem == LinkProblem_None && g_Host.Done.PictureSize != 0 && g_Host.PictureError == nullptr;
            Overlay_Stop();
        }
        return 0u;
    };
    (void)Overlay_Run({ .Name = "image", .OnDrawMenu = DrawFullMenu });
    g_LargestShare = SIZE_MAX;
    DestroyImages();
    return opens;
}

static void TestImageWithoutMemory()
{
    // so that it fits, but not with the space for images
    g_FullMenuRects = 0;
    do
        g_FullMenuRects += 50;
    while (OpenFullMenu(false) && g_FullMenuSize + PictureImageSpace <= 0x40000 + 0x4000); // some of it can stay empty
    Check(g_FullMenuSize < 0x40000 && OpenFullMenu(true), "a menu still opens if there's only enough memory to share without its image");
}

static int g_Described;
static const char* Describe()
{
    static const char* const descriptions[] = { "On", "a text that is longer than what fits", nullptr, "12345678901234567890123456789é", "123456789012345678901234567890é" };
    return descriptions[g_Described++];
}

static void TestDescribe()
{
    std::string texts[6];
    OverlayDot dots[6] = {};
    bool early = true;
    g_Host.Requests = g_Menus = 0;
    g_Overlay.StopRequested = false;
    g_Host.Next = [&](int count, DrawRequest* out)
    {
        if (count == 0)
            early = g_Described != 0;
        else
        {
            texts[count - 1] = g_Host.Done.Summary;
            dots[count - 1] = g_Host.Done.Dot;
        }
        out->Describe = count != 1 && count < 6;
        if (count == 6)
            Overlay_Stop();
        return 0u;
    };
    (void)Overlay_Run({ .Name = "describe", .OnDrawMenu = DrawMenu, .Title = "Title", .OnDescribe = Describe, .OnGetDot = [] { return g_Described == 1 ? OverlayDot_Good : OverlayDot_Error; }, .Version = "1.2.3", .Author = "somebody", .Repository = "github.com/somebody/describe" });
    Check(strcmp(g_Host.Info.Title, "Title") == 0 && strcmp(g_Host.Info.Name, "describe") == 0, "the overlay gets the title");
    Check(strcmp(g_Host.Info.PluginVersion, "1.2.3") == 0 && strcmp(g_Host.Info.Author, "somebody") == 0 && strcmp(g_Host.Info.Repository, "github.com/somebody/describe") == 0, "and the version, author and repository");
    Check(!early && g_Menus == 0 && texts[0] == "On" && texts[1].empty() && texts[2] == "a text that is longer than what", "and what's next to it when it asks, without the menu, cut off if it's too long");
    Check(texts[3].empty(), "that can be nothing");
    Check(dots[0] == OverlayDot_Good && dots[1] == OverlayDot_None && dots[2] == OverlayDot_Error, "and the dot, which is asked for after the text");
    Check(texts[4] == "12345678901234567890123456789é" && texts[5] == "123456789012345678901234567890", "only whole utf-8 characters reach the plugin list");
}

static std::string g_Calls;

static void TestStart()
{
    OverlayInfo info = {};
    info.Name = "start";
    info.OnStart = [] { g_Calls += "start "; };
    info.OnOpenMenu = [] { g_Calls += "open "; };
    info.OnDrawMenu = [] { g_Calls += "menu "; };
    info.OnDrawHud = [] { g_Calls += "hud "; };
    info.OnDescribe = [] { g_Calls += "describe "; return "On"; };
    // one request with something, after some without
    const auto run = [&](const DrawRequest& request)
    {
        g_Calls.clear();
        g_Host.Requests = 0;
        g_Overlay.StopRequested = false;
        g_Host.Next = [&](int count, DrawRequest* out)
        {
            if (count == 3)
                *out = request;
            out->Status.Height = 1080;
            if (count == 5)
                Overlay_Stop();
            return 0u;
        };
        (void)Overlay_Run(info);
        return g_Calls;
    };
    Check(run({ .Menu = true, .Opened = true }) == "start open menu ", "a plugin is told that it starts, before its menu opens");
    Check(run({ .Hud = true, .Opened = true }) == "start hud ", "or its hud");
    Check(run({ .Describe = true }) == "start describe ", "or before it's asked what it does");
    g_IsReady = false;
    g_ReadyCalls = 0;
    Check(run({}).empty(), "but not while the console may still be starting");
    Check(g_ReadyCalls == 1, "what can't wait runs as soon as kaihen knows that it has started");

    u64 started_at = 0;
    const u64 begin = g_Host.Ns;
    const auto check_time = [&]
    {
        if (started_at == 0 && !g_Calls.empty())
            started_at = g_Host.Ns;
        if (g_Host.Ns > begin + 60000000000)
            Overlay_Stop();
    };
    const auto is_in_time = [&] { return g_Calls == "start " && started_at - begin >= 30000000000 && started_at - begin < 32000000000; };
    g_Calls.clear();
    g_Overlay.StopRequested = false;
    g_Host.Next = [&](int, DrawRequest*)
    {
        check_time();
        g_Host.Ns += 1000000000;
        return 0u;
    };
    (void)Overlay_Run(info);
    Check(is_in_time(), "then it's told without them, once");

    g_Calls.clear();
    g_Overlay.StopRequested = false;
    started_at = 0;
    g_Host.Ns = begin;
    g_Host.HostStartsAt = g_Host.Attempts + 1000;
    g_OnSleep = check_time;
    (void)Overlay_Run(info);
    g_OnSleep = nullptr;
    g_Host.HostStartsAt = 0;
    Check(is_in_time(), "also without the overlay");
}

static void TestOnCloseMenu()
{
    OverlayInfo info = {};
    info.Name = "close";
    info.OnOpenMenu = [] { g_Calls += "open "; };
    info.OnDrawMenu = [] { g_Calls += "menu "; };
    info.OnDrawHud = [] { g_Calls += "hud "; };
    info.OnStop = [] { g_Calls += "stop "; };
    info.OnCloseMenu = [] { g_Calls += "close "; };
    std::string calls[9]; // before each request
    g_Host.Requests = 0;
    g_Overlay.StopRequested = false;
    g_Host.Next = [&](int count, DrawRequest* out)
    {
        calls[count] = std::exchange(g_Calls, "");
        out->Status.Height = 1080;
        // opened, drawn again, only the hud, opened, closed and opened, nothing, opened, lost, opened and stopped
        out->Menu = count != 2 && count != 5;
        out->Opened = out->Menu && count != 1;
        out->Hud = count == 2;
        if (count == 8)
            Overlay_Stop();
        return count == 7 ? HostGone : 0u;
    };
    g_Calls.clear();
    (void)Overlay_Run(info);
    Check(calls[1] == "open menu " && calls[2] == "menu " && calls[3] == "close hud " && calls[6] == "close ", "a plugin is told once when its menu was closed");
    Check(calls[4] == "open menu " && calls[5] == "close open menu ", "also if it's open again already");
    Check(calls[7] == "open menu " && calls[8] == "close ", "and if the overlay is gone");
    Check(g_Calls == "open menu close stop ", "and before it stops");
}

static bool g_CloseNow;

static void DrawClosingMenu()
{
    if (g_CloseNow)
        Overlay_CloseMenu();
}

static void TestCloseMenu()
{
    int closes[6] = {};
    g_Host.Requests = g_Host.Closes = 0;
    g_Overlay.StopRequested = false;
    g_Host.Next = [&](int count, DrawRequest* out)
    {
        closes[count] = g_Host.Closes;
        out->Status.Height = 1080;
        out->Menu = count != 3;
        out->Opened = count == 0;
        g_CloseNow = count == 1;
        // like another thread, before the menu is open and while it isn't
        if (count == 0 || count == 3)
            Overlay_CloseMenu();
        if (count == 5)
            Overlay_Stop();
        return 0u;
    };
    const Result rc = Overlay_Run({ .Name = "close", .OnDrawMenu = DrawClosingMenu });
    Check(closes[1] == 0 && closes[5] == 1, "closing the menu does nothing while it isn't open, also not to the next one");
    Check(R_SUCCEEDED(rc) && closes[2] == 1 && closes[3] == 1, "the overlay is told once to close an open one, and the plugin stays connected");

    g_Host.Requests = g_Host.Closes = 0;
    g_Overlay.StopRequested = g_CloseNow = false;
    g_Host.Next = [&](int count, DrawRequest* out)
    {
        out->Status.Height = 1080;
        out->Menu = true;
        out->Opened = count == 0;
        if (count == 1)
            Overlay_GoBack();
        if (count == 3)
            Overlay_Stop();
        return 0u;
    };
    (void)Overlay_Run({ .Name = "back", .OnDrawMenu = DrawClosingMenu });
    Check(g_Host.Backs == 1 && g_Host.Closes == 0, "or once to go back");
}

static void TestLostConnection()
{
    const auto count_lost = []
    {
        int count = 0;
        for (size_t at = 0; (at = g_Host.Log.find("lost the connection", at)) != std::string::npos; at++)
            count++;
        return count;
    };
    int after_restart = -1, after_first = -1, after_second = -1;
    g_Host.Requests = 0;
    g_Host.Log.clear();
    g_Overlay.StopRequested = false;
    g_Host.Next = [&](int count, DrawRequest*)
    {
        switch (count)
        {
        case 0:
            g_Host.Ns += 60000000000; // the console has started
            return HostGone;
        case 1:
            after_restart = count_lost();
            g_Host.HostStartsAt = g_Host.Attempts + 3;
            return HostGone;
        case 2:
            after_first = count_lost();
            g_Host.HostStartsAt = g_Host.Attempts + 3;
            return HostGone;
        }
        after_second = count_lost();
        Overlay_Stop();
        return 0u;
    };
    (void)Overlay_Run({ .Name = "lost", .OnDrawMenu = DrawMenu });
    g_Host.HostStartsAt = 0;
    Check(after_restart == 0, "it doesn't log that the overlay restarted");
    Check(after_first == 1 && after_second == 2, "but once each time that it stays away");
}

static int  g_Stops;
static bool g_WasConnected; // when it stopped

static void Stop()
{
    g_Stops++;
    g_WasConnected = g_Host.OpenServices != 0 || g_Host.OpenMemory != 0;
    // hen can still ask
    SendControl(Hen_Application);
}

static void TestStop()
{
    int requests = 0;
    bool goes_on = false;
    const auto run = [&](void (*stop)())
    {
        g_Stops = g_Host.Requests = 0;
        g_Hen.Answers.clear();
        g_Overlay.StopRequested = false;
        return Overlay_Run({ .Name = "stop", .OnDrawMenu = DrawMenu, .OnStop = stop });
    };
    g_Host.Next = [&](int count, DrawRequest*)
    {
        requests = count;
        if (count == 0)
        {
            SendControl(Hen_CreateSession);
            SendControl(Hen_Application);
        }
        if (count == 1)
        {
            goes_on = g_Stops == 0;
            SendControl(Hen_RequestExit);
        }
        return 0u;
    };
    Check(R_SUCCEEDED(run(Stop)) && goes_on && requests == 1 && g_Stops == 1 && !g_WasConnected, "when hen asks it to stop, it calls OnStop once, after its windows are gone");
    Check(g_Hen.Answers.size() == 4 && R_FAILED(g_Hen.Answers[0]) && R_SUCCEEDED(g_Hen.Answers[1]) && R_SUCCEEDED(g_Hen.Answers[2]) && R_SUCCEEDED(g_Hen.Answers[3]), "hen gets all its answers, but no session with it");

    g_Host.Next = [&](int, DrawRequest*) { Overlay_Stop(); return 0u; };
    Check(R_SUCCEEDED(run(Stop)) && g_Stops == 1, "also after Overlay_Stop");
    Check(R_SUCCEEDED(run(nullptr)) && !g_Hen.HasService && g_Hen.OpenThreads == 0, "a plugin without it has no service and no other thread");

    // while it waits to connect again
    u64 asked_at = 0;
    g_Host.HostStartsAt = g_Host.Attempts + 1000;
    g_OnSleep = [&]
    {
        if (asked_at != 0)
            return;
        asked_at = g_Host.Ns;
        SendControl(Hen_RequestExit);
    };
    const Result rc = run(Stop);
    g_OnSleep = nullptr;
    g_Host.HostStartsAt = 0;
    Check(R_SUCCEEDED(rc) && g_Stops == 1 && g_Host.Ns - asked_at < 500000000, "without the overlay it stops soon too");

    g_Hen.ThreadError = 0x55;
    Check(run(Stop) == 0x55 && g_Stops == 0, "it doesn't start if it couldn't answer hen");
    g_Hen.ThreadError = 0;
    Check(g_Hen.OpenThreads == 0 && g_Hen.OpenRuntimes == 0 && g_Host.OpenServices == 0 && g_Host.OpenMemory == 0, "nothing stays open");
}

static void TestNotify()
{
    const LinkNotification& sent = g_Host.Notification;
    const Result rc = Overlay_Notify({ .Title = "Save backed up", .Text = "Pepper Rally", .Type = OverlayNotification_Good, .DurationMs = 2000 });
    Check(R_SUCCEEDED(rc) && strcmp(sent.Title, "Save backed up") == 0 && strcmp(sent.Text, "Pepper Rally") == 0 && sent.Type == OverlayNotification_Good && sent.DurationMs == 2000, "a notification can be sent without Overlay_Run");
    // 62 letters and then one that takes 3 bytes
    const std::string long_title = std::string(62, 'a') + "\u3042", long_text(200, 'b');
    Overlay_Notify({ .Title = long_title.c_str(), .Text = long_text.c_str() });
    Check(sent.Title == std::string(62, 'a') && sent.Text == std::string(111, 'b'), "long texts are cut off, but not in the middle of a letter");
    Overlay_Notify({ .Title = "only a title" });
    Check(sent.Text[0] == 0 && sent.Type == OverlayNotification_Info && sent.DurationMs == 0, "it only needs a title");
    g_Host.NotifyResult = 0x77;
    const Result refused = Overlay_Notify({ .Title = "refused" });
    g_Host.NotifyResult = 0;
    g_Host.HostStartsAt = g_Host.Attempts + 1;
    const Result gone = Overlay_Notify({ .Title = "nobody is there" });
    g_Host.HostStartsAt = 0;
    Check(refused == 0x77 && gone == HostGone, "the sender is told if it doesn't work");
    Check(g_Host.OpenServices == 0, "and no connection stays open");
}

int main()
{
    ImGui::SetAllocatorFunctions(Allocate, Free);
    g_Host.HostStartsAt = 12;
    bool nothing_early = false, drew = false, check = false, hud_off = false, cleared = false, lost = false, again = false;
    g_Host.Next = [&](int count, DrawRequest* out)
    {
        const bool has_picture = g_Host.PictureError == nullptr && g_Host.Picture.GetScene().Count > 0;
        out->Status.GamePid = 77;
        out->Status.Height = 1080;
        switch (count)
        {
        case 0:
            nothing_early = g_Huds == 0 && g_Menus == 0 && g_Host.Done.PictureSize == 0 && g_Host.Done.HudShown && !g_Host.Done.Asks120Hz;
            out->Hud = true;
            return 0u;
        case 1:
            // only a check. another thread could have turned it off
            Overlay_SetHudShown(false);
            Plugin_Ask120Hz(true);
            return 0u;
        case 2:
            check = g_Huds == 1 && g_Menus == 0 && g_Host.Done.PictureSize == 0 && !g_Host.Done.HudShown && g_Host.Done.Asks120Hz;
            Overlay_SetHudShown(true);
            out->Hud = true;
            return 0u;
        case 3:
            drew = g_Huds == 2 && g_Menus == 0 && has_picture;
            Overlay_SetHudShown(false);
            out->Menu = out->Opened = true;
            out->Input.Touching = true;
            return 0u;
        case 4:
            hud_off = g_Huds == 2 && g_Menus == 1 && has_picture && !g_Host.Done.HudShown && Overlay_GetStatus().GamePid == 77;
            out->Menu = out->Opened = true;
            return 0u;
        case 5:
            cleared = !ImGui::IsMouseDown(0) && !ImGui::IsMouseReleased(0);
            return HostGone;
        case 6:
            lost = g_Host.OpenServices == 1 && g_Host.OpenMemory == 1 && g_Host.Done.PictureSize == 0;
            out->Menu = true;
            return 0u;
        }
        again = has_picture;
        g_StopNow = true;
        out->Menu = true;
        return 0u;
    };
    OverlayInfo info = {};
    info.Name = "a name that is longer than what fits into the message";
    info.OnDrawMenu = DrawMenu;
    info.OnOpenMenu = OpenMenu;
    info.OnDrawHud = DrawHud;
    info.HudOutsideGames = true;
    const Result rc = Overlay_Run(info);

    Check(g_Host.Attempts == 15 && g_Host.Log.find("is it installed?") != std::string::npos && g_Host.Log.find("is it installed?") == g_Host.Log.rfind("is it installed?"), "it waits for the overlay, and logs that once");
    Check(g_Host.Log.find("built for another version") != std::string::npos, "it says when it's for another version");
    Check(g_Host.Info.HasMenu && g_Host.Info.HasHud && g_Host.Info.HudOutsideGames && g_Host.Info.HudIntervalMs == 500 && strlen(g_Host.Info.Name) == 31, "it tells the overlay what it has");
    Check(g_HasStack, "it draws with a stack that is large enough for imgui");
    Check(nothing_early, "it draws nothing before it's asked");
    Check(drew, "it draws the hud");
    Check(check, "it draws nothing when it's only asked for changes");
    Check(hud_off, "it draws the menu, and can turn off the hud");
    Check(ImGui::GetIO().Fonts->Fonts[0]->Sources.Size == 7 && g_Host.Log.find("system font 4: 0x77") != std::string::npos, "the menu adds the system fonts once, and says which it can't get");
    ImFontBaked* letters = ImGui::GetIO().Fonts->Fonts[0]->GetFontBaked(20);
    const ImFontGlyph system_letter = *letters->FindGlyph(u'Ó'), letter = *letters->FindGlyph('O');
    Check(system_letter.SourceIdx == 1 && letters->FindGlyph(u'Ò')->SourceIdx == 0, "one letter comes from the system font, imgui's is wrong");
    Check(system_letter.Y1 - system_letter.Y0 < letter.Y1 - letter.Y0, "letters of the system font are made smaller");
    Check(g_MenusAtOpen == std::vector<int>{ 0, 1 }, "a plugin is told each time its menu opens, before it's drawn");
    Check(cleared, "a menu that opens doesn't see what was held before");
    Check(lost && again, "it connects again, and sends its textures again");
    Check(R_SUCCEEDED(rc) && g_Host.OpenServices == 0 && g_Host.OpenMemory == 0, "it stops and leaves nothing open");
    TestTitleBar();
    TestDescribe();
    TestImageHud();
    TestImageWithoutMemory();
    TestCloseMenu();
    TestStart();
    TestLostConnection();
    TestOnCloseMenu();
    TestScrolling();
    TestMouse();
    TestFullTexture();
    TestManySizes();
    TestScrollingAround();
    TestStick();
    TestTaps();
    TestShortcutButtons();
    TestPressedLook();
    TestWindows();
    TestRows();
    TestListSize();
    TestNestedScrollbars();
    TestDragWindow();
    TestChoiceAlignment();
    TestThemes();
    TestLongChoices();
    TestSettings();
    TestNarrowSliders();
    TestClosing();
    ImGui::DestroyContext();
    TestImages();
    TestLargePictures();
    TestNoMemory();
    TestStop();
    TestNotify();
    g_Host.Picture.Clear();
    ImGui::DestroyContext();
    return CheckResult();
}
