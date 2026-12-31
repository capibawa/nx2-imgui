// draws pictures with real threads

#include "strips.h"
#include "../../check.h"
#include <algorithm>
#include <atomic>
#include <string.h>
#include <switch.h>
#include <thread>
#include <vector>

static constexpr s32 UsualPriority = 44;

static std::atomic<bool> g_CanStart;
static std::atomic<int>  g_Started;
static std::atomic<s32>  g_Priority = UsualPriority; // of the main thread
static const auto        g_MainThread = std::this_thread::get_id();
static std::atomic<bool> g_WasInTheWay;              // drew with a priority that slows down games
static std::atomic<bool> g_HelperDrew;
static std::vector<u32>  g_Picture;
static ThreadFunc        g_Run;

Result threadCreate(Thread*, ThreadFunc run, void*, void*, size_t, int priority, int core)
{
    g_WasInTheWay = g_WasInTheWay || priority != 59 || core != 6;
    g_Run = run;
    return g_CanStart ? 0 : 1;
}
Result threadStart(Thread*)
{
    g_Started++;
    std::thread(g_Run, nullptr).detach(); // it never ends
    return 0;
}
Result threadClose(Thread*) { return 0; }
Result svcGetThreadPriority(s32* out, Handle) { *out = g_Priority; return 0; }
Result svcSetThreadPriority(Handle, u32 priority) { g_Priority = priority; return 0; }

void Screen_Copy(ScreenStrip& strip, int x0, int y0, int x1, int y1)
{
    if (std::this_thread::get_id() != g_MainThread)
        g_HelperDrew = true;
    else if (g_Priority == UsualPriority)
        g_WasInTheWay = true;
    for (int y = y0; y < y1; y++)
        std::copy_n(&strip.Pixels[y % ScreenStripHeight * ScreenWidth + x0], x1 - x0, &g_Picture[y * ScreenWidth + x0]);
}

// some pictures of a menu that changes, each on top of the one before. returns if they are the same as when drawn at once
static bool DrawPictures()
{
    static constexpr RasterTarget target = { ScreenWidth, ScreenHeight };
    static std::vector<u32> pixels[ScreenStripCount], layers[ScreenStripCount], layer(ScreenWidth * RasterTileSize);
    static ScreenStrip strips[ScreenStripCount];
    for (int i = 0; i < ScreenStripCount; i++)
    {
        pixels[i].assign(ScreenWidth * ScreenStripHeight, 0);
        strips[i].Pixels = pixels[i].data();
        layers[i].assign(ScreenWidth * ScreenLayerHeight, 0);
        strips[i].Layer = layers[i].data();
    }
    static RasterContent nothing, before, content;
    before = {};
    g_Picture.assign(ScreenWidth * ScreenHeight, 0);
    std::vector<u32> expected(ScreenWidth * ScreenHeight);
    bool same = true;
    for (int i = 0; i < 20; i++)
    {
        ImGui::NewFrame();
        ImGui::ShowDemoWindow();
        ImGui::SetNextWindowPos(ImVec2(300.0f + i * 7, 100));
        ImGui::SetNextWindowBgAlpha(0.4f);
        ImGui::Begin("moves");
        for (int line = 0; line < 30; line++)
            ImGui::Text("line %d of picture %d", line, i);
        ImGui::End();
        ImGui::Render();
        const RasterScene all = Raster_GetScene(ImGui::GetDrawData());
        std::vector<RasterBatch> batches(all.Batches, all.Batches + all.Count);
        // fades out, and is solid in some of them
        for (RasterBatch& batch : batches)
            batch.Opacity = i < 10 ? 255 : 255 - (i - 10) * 25;
        const RasterScene scene = { batches.data(), (int)batches.size() };
        Raster_GetContent(target, scene, &content);
        Strips_Draw(target, scene, Raster_FindChanges(target, before, content), strips);
        before = content;
        std::fill(expected.begin(), expected.end(), 0);
        Raster_DrawStrip(target, scene, Raster_FindChanges(target, nothing, content), expected.data(), layer.data(), 0, ScreenHeight);
        same &= g_Picture == expected && g_Priority == UsualPriority;
    }
    return same;
}

int main()
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280, 720);
    io.DisplayFramebufferScale = ImVec2(1.5f, 1.5f);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;

    Check(R_FAILED(Strips_Init()) && g_Started == 0 && DrawPictures() && !g_HelperDrew, "one thread draws everything if there can't be another one");
    g_CanStart = true;
    Check(R_SUCCEEDED(Strips_Init()) && g_Started == 1 && DrawPictures() && g_HelperDrew, "two threads draw the same, and the priority is back afterwards");
    Check(!g_WasInTheWay, "games are more important than drawing");
    return CheckResult();
}
