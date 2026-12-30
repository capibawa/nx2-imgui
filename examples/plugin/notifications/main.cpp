// sends a notification, right away or after a few seconds, to see it over a game or the home menu

#include "imgui.h"
#include "nx2-imgui/notify.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <atomic>

static constexpr s64 DelayNs = 5000000000;
static constexpr OverlayNotification Examples[] =
{
    { .Title = "Game Night", .Text = "It starts in 10 minutes", .Type = OverlayNotification_Info },
    { .Title = "Download finished", .Text = "duck.png", .Type = OverlayNotification_Good },
    { .Title = "Low battery", .Text = "The left Joy-Con 2 has 10% left", .Type = OverlayNotification_Warning },
    { .Title = "Can't save", .Text = "The SD card is full", .Type = OverlayNotification_Error },
};

static int                 g_Chosen;
static std::atomic<Result> g_LastResult;
static UEvent              g_SendLater;
static std::atomic<bool>   g_IsStopping, g_IsWaiting;
static Thread              g_Thread;
static bool                g_HasThread;

static void Send(const OverlayNotification& notification)
{
    const Result rc = Overlay_Notify(notification);
    if (R_FAILED(rc))
        Overlay_Log("can't send it: 0x%x", rc);
    g_LastResult = rc;
}

static void RunThread(void*)
{
    while (R_SUCCEEDED(waitSingle(waiterForUEvent(&g_SendLater), UINT64_MAX)) && !g_IsStopping)
    {
        const OverlayNotification notification = Examples[g_Chosen];
        // Stop wakes it up earlier
        if (R_FAILED(waitSingle(waiterForUEvent(&g_SendLater), DelayNs)))
            Send(notification);
        g_IsWaiting = false;
        if (g_IsStopping)
            return;
    }
}

static void Start()
{
    ueventCreate(&g_SendLater, true);
    Result rc = threadCreate(&g_Thread, RunThread, nullptr, nullptr, 0x4000, 0x2C, -2);
    if (R_SUCCEEDED(rc) && R_FAILED(rc = threadStart(&g_Thread)))
        threadClose(&g_Thread);
    g_HasThread = R_SUCCEEDED(rc);
    if (!g_HasThread)
        Overlay_Log("can't start the thread: 0x%x", rc);
}

static void Stop()
{
    if (!g_HasThread)
        return;
    g_IsStopping = true;
    ueventSignal(&g_SendLater);
    threadWaitForExit(&g_Thread);
    threadClose(&g_Thread);
}

static void DrawMenu()
{
    static constexpr float width = 420;
    static constexpr const char* names[] = { "Info", "Good", "Warning", "Error" };
    Theme::BeginWindow("Notifications");
    ImGui::BeginDisabled(g_IsWaiting);
    Theme::Settings(width).Choice("Type", &g_Chosen, names);
    ImGui::Spacing();
    const ImVec2 size((width - Theme::Gap) / 2, 0);
    if (Theme::MainButton("Send", size))
        Send(Examples[g_Chosen]);
    ImGui::SameLine();
    if (g_HasThread && Theme::Button(g_IsWaiting ? "Waiting..." : "Send in 5 seconds", size))
    {
        g_IsWaiting = true;
        ueventSignal(&g_SendLater);
    }
    ImGui::EndDisabled();
    if (R_FAILED(g_LastResult))
        Theme::TextWrapped(Theme::ErrorColor, width, "Can't send it, see /logs/nx2-imgui-notifications.log");
    if (Theme::IsBackPressed())
        Overlay_GoBack();
    Theme::EndWindow();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-notifications";
    info.Title = "Notifications";
    info.OnDrawMenu = DrawMenu;
    info.OnStart = Start;
    info.OnStop = Stop;
    return Overlay_Run(info);
}
