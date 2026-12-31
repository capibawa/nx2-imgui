// draws the hud with every combination of its settings and checks each letter and box

#include "hud.h"
#include "imgui.h"
#include "ui.h"
#include "../../check.h"
#include <algorithm>
#include <math.h>
#include <string.h>
#include <map>
#include <vector>

static u64 g_Ns = 1000000000;
u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
void Overlay_Log(const char*, ...) {}

static constexpr int ScreenWidth = 1920, ScreenHeight = 1080, Margin = 12;

struct Box
{
    float X0, Y0, X1, Y1;
    float Letter; // from its place in the texture, 0 for boxes
    ImU32 Color;
};
struct Picture
{
    HudRect          Rect;
    std::vector<Box> Boxes; // without the background
};

static bool IsWhole(float v) { return fabsf(v - roundf(v)) < 0.01f; }

static Picture Draw(const Settings& settings, const HudData& data)
{
    const OverlayStatus status = { .Width = ScreenWidth, .Height = ScreenHeight };
    const float scale = ScreenHeight / 720.0f;
    g_Ns += 500000000;
    Ui_NewFrame({}, status);
    Picture picture = { Hud_Draw(settings, data) };
    Ui_Render();
    for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
        texture->SetStatus(ImTextureStatus_OK);
    const ImU32 background = IM_COL32(12, 14, 20, settings.Background * 255 / 100);
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawCmd& cmd : list->CmdBuffer)
            for (unsigned i = 0; i < cmd.ElemCount;)
            {
                const ImDrawIdx* idx = &list->IdxBuffer[cmd.IdxOffset + i];
                const ImDrawVert& a = list->VtxBuffer[cmd.VtxOffset + idx[0]];
                if ((a.col & 0xFFFFFF) == (background & 0xFFFFFF))
                {
                    i += 3;
                    continue;
                }
                const ImDrawVert& c = list->VtxBuffer[cmd.VtxOffset + idx[2]];
                picture.Boxes.push_back({ a.pos.x * scale, a.pos.y * scale, c.pos.x * scale, c.pos.y * scale, a.uv.x != c.uv.x ? 1 + a.uv.x + a.uv.y * 1000 : 0, a.col });
                i += 6;
            }
    return picture;
}

struct Problems
{
    int Blurry, UnequalLetters, Outside, Overlapping, CutOff, Uneven, NotInCorner, DifferentCorner, OffScreen;
};

static bool Overlap(const Box& a, const Box& b)
{
    // some letters are a bit wider than their place
    const float slack = a.Letter != 0 && b.Letter != 0 ? 1.0f : 0.01f;
    return a.X0 < b.X1 - slack && b.X0 < a.X1 - slack && a.Y0 < b.Y1 - 0.01f && b.Y0 < a.Y1 - 0.01f;
}

static bool IsInside(const Box& a, const Box& b) { return a.X0 >= b.X0 && a.X1 <= b.X1 && a.Y0 >= b.Y0 && a.Y1 <= b.Y1; }

static void Inspect(const Picture& picture, const Settings& settings, const HudData& data, Problems* out)
{
    const HudRect& rect = picture.Rect;
    // there's nothing to show
    if (rect.Width == 0)
    {
        out->Outside += !picture.Boxes.empty();
        return;
    }
    const float right = rect.X + rect.Width, bottom = rect.Y + rect.Height;
    out->OffScreen += rect.X < Margin || rect.Y < Margin || right > ScreenWidth - Margin || bottom > ScreenHeight - Margin;
    out->NotInCorner += (settings.Corner & 1 ? ScreenWidth - right : rect.X) != Margin || (settings.Corner & 2 ? ScreenHeight - bottom : rect.Y) != Margin;

    // letters are a fraction off, imgui's textures of them have two pixels for each on the screen
    std::map<float, float> fractions;
    float space[4] = { 1e9f, 1e9f, 1e9f, 1e9f }; // left, right, top, bottom
    for (const Box& box : picture.Boxes)
    {
        out->Blurry += !IsWhole(box.Y0) || !IsWhole(box.Y1) || (box.Letter == 0 && (!IsWhole(box.X0) || !IsWhole(box.X1)));
        if (box.Letter != 0)
            out->UnequalLetters += !IsWhole(box.X0 - fractions.try_emplace(box.Letter, box.X0).first->second);
        space[0] = fminf(space[0], box.X0 - rect.X);
        space[1] = fminf(space[1], right - box.X1);
        space[2] = fminf(space[2], box.Y0 - rect.Y);
        space[3] = fminf(space[3], bottom - box.Y1);
    }
    static constexpr float smallest = 3;
    out->Outside += space[0] < smallest || space[1] < smallest || space[2] < smallest || space[3] < smallest;
    // round letters are a pixel higher than others, and a p or y at the bottom is a bit lower. in the bar, the
    // frame rate is larger than the rest and stands on the same line
    // without it, that p can be all there is
    const bool is_text_bar = settings.Layout == Layout_Bar && data.Game.Stats.State != GameStatsState_Ok;
    out->Uneven += space[3] > space[2] + (settings.Layout == Layout_Bar ? 4.01f : 1.01f) || space[3] < space[2] - (is_text_bar ? 5.01f : 4.01f);
    // some letters stand a bit further from the side. without the lows, there can be nothing on the right. the same
    // without frames and the load of the gpu
    out->Uneven += (data.Game.Stats.State == GameStatsState_Ok ? settings.Lows != Lows_Off : settings.GpuLoad) && fabsf(space[0] - space[1]) > 3.01f;

    for (const Box& a : picture.Boxes)
    {
        int corners = 0; // of a letter, in boxes
        for (const Box& b : picture.Boxes)
        {
            if (&a == &b || !Overlap(a, b))
                continue;
            // the graph is on top of its background
            out->Overlapping += (a.Letter != 0) == (b.Letter != 0) && !IsInside(a, b) && !IsInside(b, a);
            if (a.Letter != 0 && b.Letter == 0)
                for (const float x : { a.X0, a.X1 })
                    for (const float y : { a.Y0, a.Y1 })
                        corners += x > b.X0 && x <= b.X1 && y > b.Y0 && y <= b.Y1;
        }
        out->CutOff += corners != 0 && corners != 4;
    }
}

static bool AreSame(const Picture& a, const Picture& b)
{
    if (a.Boxes.size() != b.Boxes.size() || a.Rect.Width != b.Rect.Width || a.Rect.Height != b.Rect.Height)
        return false;
    for (size_t i = 0; i < a.Boxes.size(); i++)
        if (fabsf(a.Boxes[i].X0 - a.Rect.X - b.Boxes[i].X0 + b.Rect.X) > 0.02f || fabsf(a.Boxes[i].Y0 - a.Rect.Y - b.Boxes[i].Y0 + b.Rect.Y) > 0.02f)
            return false;
    return true;
}

static HudData GetData(int cores, int load, int fps)
{
    HudData data = {};
    data.Game.Stats = { .Fps = (u32)fps, .FrameMs = 1000.0f / fps, .CoreCount = cores };
    memset(data.Game.Stats.CoreLoad, load, sizeof(data.Game.Stats.CoreLoad));
    for (int i = 0; i < FrameColumnCount; i++)
        for (int frame = 0; frame < 20; frame++)
        {
            const float ms = i % 30 == 7 && frame == 0 ? 50 : 1000.0f / fps;
            data.Game.Times.Add(1000000 + i * FrameColumnMs, &ms, 1);
        }
    data.Summary = data.Game.Times.Summarize();
    data.System = { load, 61, 54, 37, load };
    return data;
}

// calls check(settings) for each, the corners last
template <typename F>
static void ForEachSettings(F&& check)
{
    Settings s;
    for (s.TextSize = 0; s.TextSize < 3; s.TextSize++)
        for (s.Layout = 0; s.Layout < 3; s.Layout++)
            for (s.Lows = 0; s.Lows < 3; s.Lows++)
                for (s.Graph = 0; s.Graph < 2; s.Graph++)
                    for (s.CpuLoad = 0; s.CpuLoad < 3; s.CpuLoad++)
                        for (s.GpuLoad = 0; s.GpuLoad < 2; s.GpuLoad++)
                            for (s.Temperature = 0; s.Temperature < 3; s.Temperature++)
                                for (s.Battery = 0; s.Battery < 2; s.Battery++)
                                    for (s.Corner = 0; s.Corner < 4; s.Corner++)
                                        check(s);
}

static void TestAll(const HudData& data, const char* name)
{
    Problems problems = {};
    Picture first;
    ForEachSettings([&](const Settings& settings)
    {
        const Picture picture = Draw(settings, data);
        if (settings.Corner == 0)
        {
            Inspect(picture, settings, data, &problems);
            first = picture;
            return;
        }
        Problems corner = {};
        Inspect(picture, settings, data, &corner);
        problems.Blurry += corner.Blurry;
        problems.UnequalLetters += corner.UnequalLetters;
        problems.NotInCorner += corner.NotInCorner;
        problems.OffScreen += corner.OffScreen;
        problems.DifferentCorner += !AreSame(first, picture);
    });
    const auto check = [&](int count, const char* what)
    {
        char text[128];
        snprintf(text, sizeof(text), "%s: %s", name, what);
        Check(count == 0, text);
    };
    check(problems.Blurry, "all edges are on whole pixels");
    check(problems.UnequalLetters, "a letter looks the same everywhere");
    check(problems.Outside, "nothing leaves the background");
    check(problems.Overlapping, "nothing overlaps");
    check(problems.CutOff, "numbers are inside of their boxes");
    check(problems.Uneven, "the space at opposite sides is the same");
    check(problems.OffScreen, "it fits the screen");
    check(problems.NotInCorner, "it's in its corner");
    check(problems.DifferentCorner, "it looks the same in each corner");
}

static void TestStaysInPlace()
{
    HudData low = GetData(6, 5, 60), high = GetData(6, 99, 60), full = GetData(6, 100, 60);
    full.Summary = low.Summary;
    // this one hardly ever gets longer
    low.System.BatteryCharge = high.System.BatteryCharge = full.System.BatteryCharge = 50;
    int moved = 0;
    ForEachSettings([&](const Settings& settings)
    {
        if (settings.Corner != 0)
            return;
        const HudRect a = Draw(settings, low).Rect, b = Draw(settings, high).Rect, c = Draw(settings, full).Rect;
        moved += a.Width != b.Width || a.Height != b.Height || a.Width != c.Width || a.Height != c.Height;
    });
    Check(moved == 0, "it keeps its size when the numbers get longer");
}

// it had more than 99 fps for a while, like in a loading screen
static void TestFpsInBar()
{
    const HudData usual = GetData(6, 42, 60);
    HudData after = usual, fast = usual, slow = usual;
    after.Summary.MaxFps = fast.Summary.MaxFps = 120;
    fast.Game.Stats.Fps = 120;
    slow.Game.Stats.Fps = 5;
    const auto get_space = [](const Picture& picture) { return picture.Boxes.front().X0 - picture.Rect.X; };
    Settings alone;
    alone.Layout = Layout_Bar;
    Settings all = alone;
    alone.Lows = alone.Graph = alone.CpuLoad = alone.GpuLoad = alone.Temperature = alone.Battery = 0;
    bool is_at_edge = true, is_same = true, stays = true;
    for (int size = 0; size < 3; size++)
    {
        alone.TextSize = all.TextSize = size;
        for (const Settings& settings : { alone, all })
            is_at_edge &= get_space(Draw(settings, after)) == get_space(Draw(settings, usual));
        is_same &= AreSame(Draw(alone, after), Draw(alone, usual));
        stays &= Draw(all, after).Rect.Width == Draw(all, fast).Rect.Width && Draw(all, slow).Rect.Width == Draw(all, usual).Rect.Width;
    }
    Check(is_at_edge, "in the bar, the frame rate starts at the edge, also after a higher one");
    Check(is_same, "alone, it has no space for more digits");
    Check(stays, "otherwise the rest doesn't move when it gets longer");
}

static void TestBatteryGap()
{
    // between the icon and the first digit, which is a 1 in both
    const auto get_gap = [](const Settings& settings, int charge)
    {
        HudData data = GetData(6, 50, 60);
        data.System.BatteryCharge = charge;
        const std::vector<Box> boxes = Draw(settings, data).Boxes;
        const auto icon = std::find_if(boxes.rbegin(), boxes.rend(), [](const Box& box) { return box.Letter == 0; });
        float right = 0;
        for (auto box = icon; box < icon + 6; box++)
            right = std::max(right, box->X1);
        return icon.base()->X0 - right;
    };
    Settings s;
    int uneven = 0;
    for (s.TextSize = 0; s.TextSize < 3; s.TextSize++)
        for (int layout : { Layout_Panel, Layout_Bar })
        {
            s.Layout = layout;
            uneven += get_gap(s, 100) != get_gap(s, 15) || get_gap(s, 100) < 8;
        }
    Check(uneven == 0, "the battery's number is as far from its icon with two digits as with three");
}

static void TestUnknown()
{
    HudData data = GetData(0, 50, 60);
    data.System = { UnknownStat, UnknownStat, UnknownStat, UnknownStat, UnknownStat };
    Settings on, off;
    on.Temperature = Temperature_All;
    off.CpuLoad = off.GpuLoad = off.Temperature = off.Battery = 0;
    bool same = true;
    for (int layout = 0; layout < 3; layout++)
    {
        on.Layout = off.Layout = layout;
        same &= AreSame(Draw(on, data), Draw(off, data));
    }
    Check(same, "what is unknown is left out");

    data.Game.Times.Clear();
    data.Summary = data.Game.Times.Summarize();
    const HudRect empty = Draw(on, data).Rect, full = Draw(on, GetData(0, 50, 60)).Rect;
    Check(empty.Width == full.Width, "it's as wide before there are frame times");
}

static void TestWithoutFrames()
{
    HudData data = GetData(6, 42, 60);
    data.Game.Stats.State = GameStatsState_NoFrames;
    TestAll(data, "without frames");
    HudData no_cores = data;
    no_cores.Game.Stats.CoreCount = 0;
    TestAll(no_cores, "without frames and cores");

    bool same = true, smaller = true, has_rest = true, is_empty = true;
    for (int layout = 0; layout < 3; layout++)
    {
        Settings all;
        all.Layout = layout;
        all.Temperature = Temperature_All;
        Settings no_frame_settings = all;
        no_frame_settings.Lows = no_frame_settings.Graph = 0;
        const Picture picture = Draw(all, data);
        // the same as without anything to say about them, whatever the last numbers were
        for (const GameStatsState state : { GameStatsState_NoAccess, GameStatsState_NoData, GameStatsState_NoFrames })
        {
            HudData zero = data;
            zero.Game.Stats.State = state;
            zero.Game.Stats.Fps = 0;
            zero.Game.Times.Clear();
            zero.Summary = {};
            same &= AreSame(picture, Draw(all, zero)) && AreSame(picture, Draw(no_frame_settings, zero));
        }
        const HudRect full = Draw(all, GetData(6, 42, 60)).Rect;
        smaller &= layout == Layout_Bar ? picture.Rect.Width < full.Width : picture.Rect.Height < full.Height && picture.Rect.Width == full.Width;
        // each of the others is still there
        for (int Settings::*part : { &Settings::CpuLoad, &Settings::GpuLoad, &Settings::Temperature, &Settings::Battery })
        {
            Settings without = all;
            without.*part = 0;
            has_rest &= Draw(without, data).Boxes.size() < picture.Boxes.size();
        }
        Settings none = all;
        none.CpuLoad = none.GpuLoad = none.Temperature = none.Battery = 0;
        const Picture empty = Draw(none, data);
        is_empty &= empty.Rect.Width == 0 && empty.Boxes.empty();
    }
    Check(same && smaller, "without frames, there is nothing about them, not even a 0 or why");
    Check(has_rest, "the load, temperatures and battery stay in each layout");
    Check(is_empty, "without anything else, there isn't an empty box");
}

// the labels are the most transparent letters
static unsigned GetLabelAlpha(int background)
{
    Settings settings;
    settings.Background = background;
    unsigned alpha = 255;
    for (const Box& box : Draw(settings, GetData(6, 42, 60)).Boxes)
        if (box.Letter != 0)
            alpha = std::min(alpha, (unsigned)(box.Color >> IM_COL32_A_SHIFT));
    return alpha;
}

static void TestLabels()
{
    const unsigned usual = GetLabelAlpha(Settings().Background);
    Check(GetLabelAlpha(0) > GetLabelAlpha(30) && GetLabelAlpha(30) > usual && GetLabelAlpha(0) < 255, "labels are lighter with less background");
    Check(GetLabelAlpha(100) == usual, "but not darker with more");
}

int main()
{
    Ui_Init();
    TestAll(GetData(6, 42, 60), "usual");
    TestAll(GetData(8, 100, 120), "long numbers");
    TestAll(GetData(7, 0, 30), "short numbers");
    TestStaysInPlace();
    TestFpsInBar();
    TestBatteryGap();
    TestUnknown();
    TestWithoutFrames();
    TestLabels();
    ImGui::DestroyContext();
    return CheckResult();
}
