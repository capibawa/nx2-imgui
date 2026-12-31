#include "strips.h"
#include "../plugin/start_thread.h"
#include <atomic>
#include <switch.h>

static constexpr int    HelperCore = 6;  // with the plugin's own, 7, the only ones that games don't use
// the last one. when a large menu changes all the time, the game would get as few as half of its frames with the usual one
static constexpr int    Priority = 59;
static constexpr size_t StackSize = 0x4000;

struct Job
{
    RasterTarget     Target;
    RasterScene      Scene;
    RasterChanges    Changes;
    ScreenStrip*     Strips;
    StripCopy        Copy;
    std::atomic<int> Next;
};

static Job       g_Job;
static Thread    g_Helper;
static bool      g_HasHelper;
static Semaphore g_HasJob, g_IsDone;
static s32       g_UsualPriority;

static void Draw(ScreenStrip& strip)
{
    static_assert(ScreenStripHeight % RasterTileSize == 0 && ScreenLayerHeight == RasterTileSize);
    Raster_Draw(g_Job.Target, g_Job.Scene, g_Job.Changes, strip.Pixels, strip.Layer, ScreenStripHeight, g_Job.Next,
                [&](int x0, int y0, int x1, int y1) { g_Job.Copy(strip, x0, y0, x1, y1); });
}

static void RunHelper(void*)
{
    while (true)
    {
        semaphoreWait(&g_HasJob);
        Draw(g_Job.Strips[1]);
        semaphoreSignal(&g_IsDone);
    }
}

Result Strips_Init()
{
    static_assert(ScreenStripCount == 2);
    svcGetThreadPriority(&g_UsualPriority, CUR_THREAD_HANDLE);
    semaphoreInit(&g_HasJob, 0);
    semaphoreInit(&g_IsDone, 0);
    // this fails before kaihen 1.0.0, where plugins only have one core
    const Result rc = StartThread(&g_Helper, RunHelper, nullptr, StackSize, Priority, HelperCore);
    g_HasHelper = R_SUCCEEDED(rc);
    return rc;
}

void Strips_Draw(const RasterTarget& target, const RasterScene& scene, const RasterChanges& changes, ScreenStrip* strips, StripCopy copy)
{
    g_Job.Target = target;
    g_Job.Scene = scene;
    g_Job.Changes = changes;
    g_Job.Strips = strips;
    g_Job.Copy = copy;
    g_Job.Next = 0;
    if (g_HasHelper)
        semaphoreSignal(&g_HasJob);
    svcSetThreadPriority(CUR_THREAD_HANDLE, Priority);
    Draw(strips[0]);
    svcSetThreadPriority(CUR_THREAD_HANDLE, g_UsualPriority);
    if (g_HasHelper)
        semaphoreWait(&g_IsDone);
}
