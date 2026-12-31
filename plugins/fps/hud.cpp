#include "hud.h"
#include "nx2-imgui/theme/style.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// everything here is in whole pixels of the screen, so that it's sharp. imgui's units have 1.5 of
// them, so sizes in units have to be even
struct HudSize
{
    int Unit, Text, Label, Big;
};
static constexpr HudSize HudSizes[] = { { 6, 12, 16, 24 }, { 8, 16, 20, 32 }, { 10, 20, 24, 40 } };

static constexpr int   Margin = 8;
static constexpr int   UsualCoreCount = 6;
static constexpr float SlowFrameMs = 4; // more than the average around it, then it gets another color

static constexpr ImU32 EmptyColor = IM_COL32(255, 255, 255, 30);
static constexpr ImU32 SeparatorColor = IM_COL32(255, 255, 255, 60);
static constexpr ImU32 GraphColor = Theme::AccentColor.Dark;
static constexpr ImU32 GraphFillColor = (GraphColor & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 80);
static constexpr ImU32 TextColor = IM_COL32_WHITE;

static ImDrawList* g_List; // null while the size is measured
static float       g_Scale;
static HudSize     g_Size;
static ImU32       g_LabelColor;
// in pixels
static int         g_LowestLetter; // where the lowest letter so far ends
static int         g_Unit, g_Letter, g_Pad, g_Gap, g_RowHeight, g_Column;

static int ToPixels(float units) { return (int)lroundf(units * g_Scale); }
static int RoundUp(int value, int step) { return (value + step - 1) / step * step; }

struct Text
{
    char Data[24];
    __attribute__((format(printf, 2, 3))) Text(const char* format, ...)
    {
        va_list args;
        va_start(args, format);
        vsnprintf(Data, sizeof(Data), format, args);
        va_end(args);
    }
};

// ---- drawing

static void DrawRect(int x, int y, int width, int height, ImU32 color)
{
    if (g_List == nullptr || width <= 0 || height <= 0)
        return;
    // AddRectFilled would make the edges soft
    g_List->PrimReserve(6, 4);
    g_List->PrimRect(ImVec2(x / g_Scale, y / g_Scale), ImVec2((x + width) / g_Scale, (y + height) / g_Scale), color);
}

// capital letters and digits are between these
static const ImFontGlyph* GetCapital(int size) { return ImGui::GetFont()->GetFontBaked(size)->FindGlyph('E'); }
static int GetTextHeight(int size)
{
    const ImFontGlyph* glyph = GetCapital(size);
    return ToPixels(glyph->Y1 - glyph->Y0);
}
// all letters are as wide. imgui would put them between pixels, then the same digit looks different each time
static int GetLetterWidth(int size) { return ToPixels(GetCapital(size)->AdvanceX); }

// y is where the letters stand. returns the end
static int DrawText(int x, int y, int size, ImU32 color, const char* text)
{
    ImFontBaked* font = ImGui::GetFont()->GetFontBaked(size);
    const float top = y / g_Scale - GetCapital(size)->Y1;
    if (strpbrk(text, "gpqy") != nullptr)
        g_LowestLetter = std::max(g_LowestLetter, y + ToPixels(font->FindGlyph('p')->Y1 - GetCapital(size)->Y1));
    for (const char* end = text + strlen(text); text < end; x += GetLetterWidth(size))
    {
        unsigned int letter;
        text += ImTextCharFromUtf8(&letter, text, end);
        // it's loaded while the size is measured, that can't be done while drawing
        const ImFontGlyph* glyph = font->FindGlyph((ImWchar)letter);
        if (g_List != nullptr && glyph->Visible)
            ImGui::GetFont()->RenderChar(g_List, size, ImVec2(x / g_Scale, top), color, (ImWchar)letter);
    }
    return x;
}

// how wide something is that draw(x) draws
template <typename F>
static int Measure(F&& draw)
{
    ImDrawList* list = g_List;
    g_List = nullptr;
    const int width = draw(0);
    g_List = list;
    return width;
}
static int GetWidth(int size, const char* text) { return Measure([&](int x) { return DrawText(x, 0, size, 0, text); }); }

// for the big number. the space in front of its first digit is larger than the one of small letters below it
static int DrawBigNumber(int x, int y, u32 number)
{
    return DrawText(x - ToPixels(GetCapital(g_Size.Big)->X0), y, g_Size.Big, TextColor, Text("%u", number).Data);
}
static void DrawTextRight(int right, int y, int size, ImU32 color, const char* text) { DrawText(right - GetWidth(size, text), y, size, color, text); }

static int DrawPair(int x, int y, const char* name, ImU32 color, const char* value)
{
    return DrawText(DrawText(x, y, g_Size.Text, g_LabelColor, name) + g_Unit * 5 / 4, y, g_Size.Text, color, value);
}

// next to something that ends at x. it always has space for 100%, so that the rest doesn't move
static int DrawPercent(int x, int y, int value) { return DrawText(x + g_Unit * 2 / 3, y, g_Size.Text, TextColor, Text("%3d%%", value).Data); }

template <typename F>
static void DrawRight(int right, F&& draw) { draw(right - Measure(draw)); }

// where text stands that is in the middle of a row
static int GetRowTextY(int y, int height)
{
    const int text = GetTextHeight(g_Size.Text);
    return y + (height - text) / 2 + text;
}

// ---- parts

static ImU32 GetLoadColor(int load) { return load >= 90 ? IM_COL32(210, 60, 60, 255) : load >= 70 ? IM_COL32(190, 130, 30, 255) : ImU32(Theme::MainColor); }
static ImU32 GetChipColor(int temp) { return temp >= 85 ? Theme::ErrorColor : temp >= 75 ? Theme::BusyColor : TextColor; }

static int GetOverallLoad(const GameStats& stats)
{
    int sum = 0;
    for (int i = 0; i < stats.CoreCount; i++)
        sum += stats.CoreLoad[i];
    return (sum + stats.CoreCount / 2) / stats.CoreCount;
}

// 3 digits if there was a frame rate that has them, so that the rest doesn't move all the time
static int GetFpsDigits(const HudData& data) { return data.Game.Stats.Fps >= 100 || data.Summary.MaxFps >= 99.5f ? 3 : 2; }
static Text GetFpsText(float fps, int digits) { return fps > 0 ? Text("%*.0f", digits, fps) : Text("%*s", digits, "-"); }

static int DrawLows(int x, int y, const Settings& settings, const HudData& data)
{
    const int digits = GetFpsDigits(data);
    if (settings.Lows == Lows_OnePercent)
        return DrawPair(x, y, "1% low", TextColor, GetFpsText(data.Summary.LowFps, digits).Data);
    x = DrawPair(x, y, "Min", TextColor, GetFpsText(data.Summary.MinFps, digits).Data);
    return DrawPair(x + 2 * g_Unit, y, "Max", TextColor, GetFpsText(data.Summary.MaxFps, digits).Data);
}

// as many of the newest frame times as fit. slow frames stick out at the top
static void DrawGraph(int x, int y, int width, int height, const HudData& data)
{
    // a steady game fills a bit less than half of it
    const float fps = data.Summary.AverageFps, top = fps > 100 ? 20 : fps > 50 ? 40 : fps > 25 ? 80 : 160;
    const int line = ToPixels(1), bottom = y + height, count = std::min(width / g_Column, FrameColumnCount);
    const auto get_height = [&](float ms) { return std::max((int)lroundf(std::min(ms / top, 1.0f) * height), line); };
    DrawRect(x, y, width, height, EmptyColor);
    x += width - count * g_Column;
    for (int i = FrameColumnCount - count; i < FrameColumnCount; i++, x += g_Column)
    {
        const FrameColumn& column = data.Game.Times.Get(i);
        if (column.Count == 0)
            continue;
        const float average = column.SumMs / column.Count;
        const int level = get_height(average);
        DrawRect(x, bottom - level + line, g_Column, level - line, GraphFillColor);
        DrawRect(x, bottom - level, g_Column, line, GraphColor);
        if (column.SlowestMs > average + SlowFrameMs)
        {
            const int slow = get_height(column.SlowestMs);
            DrawRect(x, bottom - slow, g_Column, slow - level, Theme::BusyColor);
        }
    }
}

// a box for each core that fills up
static void DrawCores(int x, int y, int box, int gap, bool numbers, const GameStats& stats)
{
    for (int i = 0; i < stats.CoreCount; i++, x += box + gap)
    {
        const int load = stats.CoreLoad[i], full = (g_RowHeight * load + 50) / 100;
        DrawRect(x, y, box, g_RowHeight - full, EmptyColor);
        DrawRect(x, y + g_RowHeight - full, box, full, GetLoadColor(load));
        const Text text("%d", load);
        if (numbers)
            DrawText(x + (box - GetWidth(g_Size.Text, text.Data)) / 2, GetRowTextY(y, g_RowHeight), g_Size.Text, TextColor, text.Data);
    }
}

static void DrawMeter(int x, int y, int width, int load, ImU32 color)
{
    const int full = (width * load + 50) / 100;
    DrawRect(x, y, full, g_RowHeight, color);
    DrawRect(x + full, y, width - full, g_RowHeight, EmptyColor);
    DrawTextRight(x + width - g_Unit / 2, GetRowTextY(y, g_RowHeight), g_Size.Text, TextColor, Text("%d%%", load).Data);
}

static ImU32 GetBatteryColor(const SystemStats& system) { return system.Charging ? Theme::GoodColor : system.BatteryCharge <= 20 ? Theme::ErrorColor : TextColor; }

// as high as the text next to it. returns the end
static int DrawBatteryIcon(int x, int y, const SystemStats& system)
{
    const int height = GetTextHeight(g_Size.Text), width = height * 2, top = y - height;
    const int line = ToPixels(1), space = line * 2, inside = width - 2 * space;
    // the corners are left out, that makes them look round
    DrawRect(x + line, top, width - 2 * line, line, g_LabelColor);
    DrawRect(x + line, y - line, width - 2 * line, line, g_LabelColor);
    DrawRect(x, top + line, line, height - 2 * line, g_LabelColor);
    DrawRect(x + width - line, top + line, line, height - 2 * line, g_LabelColor);
    const int tip = height / 4;
    DrawRect(x + width, top + tip, line, height - 2 * tip, g_LabelColor);
    DrawRect(x + space, top + space, std::max((inside * system.BatteryCharge + 50) / 100, 1), height - 2 * space, GetBatteryColor(system));
    return x + width + line;
}

static int DrawBattery(int x, int y, const SystemStats& system)
{
    // it changes slowly, so it doesn't need space for 100% all the time
    return DrawText(DrawBatteryIcon(x, y, system) + g_Unit * 5 / 4, y, g_Size.Text, GetBatteryColor(system), Text("%d%%", system.BatteryCharge).Data);
}

static int DrawTemp(int x, int y, const char* name, int temp, ImU32 color) { return DrawPair(x, y, name, color, Text("%2d°", temp).Data); }

// what is on, and known
struct Shown
{
    bool Frames, Cpu, Gpu, Chip, Board, BatteryTemp, Battery;
    bool operator==(const Shown&) const = default;
};

static Shown GetShown(const Settings& settings, const HudData& data)
{
    const SystemStats& system = data.System;
    const bool all = settings.Temperature == Temperature_All;
    return {
        data.Game.Stats.State == GameStatsState_Ok,
        settings.CpuLoad != CpuLoad_Off && data.Game.Stats.CoreCount > 0,
        settings.GpuLoad && system.GpuLoad != UnknownStat,
        settings.Temperature != Temperature_Off && system.ChipTemp != UnknownStat,
        all && system.BoardTemp != UnknownStat,
        all && system.BatteryTemp != UnknownStat,
        settings.Battery && system.BatteryCharge != UnknownStat,
    };
}

// then the rest can't move, because there isn't any
static bool IsFpsAlone(const Shown& shown, const Settings& settings) { return shown == Shown{ .Frames = true } && settings.Lows == Lows_Off && !settings.Graph; }

// ---- layouts. they start at x and y and return the end

struct Point
{
    int X, Y;
};

// y is the end of the last row. a p or y goes below it. with all of that as extra space the bottom looks too large,
// with none too small
static int EndLayout(int y) { return y + std::max(g_LowestLetter - y, 0) / 2 + g_Pad; }

// the frame rate is in it. without that, what would come below it is at the top
static int GetFirstRow(int top, const Shown& shown) { return top + g_Pad + (shown.Frames ? GetTextHeight(g_Size.Big) : -g_Gap); }

static Point DrawPanel(int left, int top, const Settings& settings, const HudData& data)
{
    const GameStats& stats = data.Game.Stats;
    const SystemStats& system = data.System;
    const Shown shown = GetShown(settings, data);
    // the boxes of the cores decide how wide it is, also while they are off. a column of the graph fits everywhere
    const int cores = stats.CoreCount > 0 ? stats.CoreCount : UsualCoreCount, name = RoundUp(3 * g_Letter + g_Unit, g_Column), gap = g_Column;
    const int box = RoundUp(std::max((24 * g_Letter + gap) / cores - gap, 3 * g_Letter + 2 * gap), g_Column);
    const int width = name + cores * (box + gap) - gap;
    const int x = left + g_Pad, right = x + width;
    int y = GetFirstRow(top, shown), end = x;
    if (shown.Frames)
    {
        end = DrawBigNumber(x, y, stats.Fps);
        end = DrawText(end + g_Unit, y, g_Size.Label, g_LabelColor, "FPS");
        if (settings.Lows != Lows_Off)
            DrawRight(right, [&](int start) { return DrawLows(start, y, settings, data); });
    }

    if (shown.Frames && settings.Graph)
    {
        const int height = g_RowHeight * 2;
        DrawGraph(x, y + g_Gap, width, height, data);
        y += g_Gap + height;
    }
    if (shown.Cpu)
    {
        y += g_Gap;
        DrawText(x, GetRowTextY(y, g_RowHeight), g_Size.Text, g_LabelColor, "CPU");
        if (settings.CpuLoad == CpuLoad_EachCore)
            DrawCores(x + name, y, box, gap, true, stats);
        else
            DrawMeter(x + name, y, width - name, GetOverallLoad(stats), GetLoadColor(GetOverallLoad(stats)));
        y += g_RowHeight;
    }
    if (shown.Gpu)
    {
        y += g_Gap;
        DrawText(x, GetRowTextY(y, g_RowHeight), g_Size.Text, g_LabelColor, "GPU");
        DrawMeter(x + name, y, width - name, system.GpuLoad, Theme::MainColor);
        y += g_RowHeight;
    }
    const int text_height = GetTextHeight(g_Size.Text);
    const bool all = settings.Temperature == Temperature_All;
    if (all && (shown.Chip || shown.Board))
    {
        y += g_Gap + text_height;
        if (shown.Chip)
            DrawTemp(x, y, "Chip", system.ChipTemp, GetChipColor(system.ChipTemp));
        if (shown.Board)
            DrawRight(right, [&](int start) { return DrawTemp(start, y, "Board", system.BoardTemp, TextColor); });
    }
    const bool chip = !all && shown.Chip;
    if (chip || shown.BatteryTemp || shown.Battery)
    {
        y += g_Gap + text_height;
        if (chip)
            DrawTemp(x, y, "Chip", system.ChipTemp, GetChipColor(system.ChipTemp));
        else if (shown.BatteryTemp)
            DrawTemp(x, y, "Battery", system.BatteryTemp, TextColor);
        else
            DrawText(x, y, g_Size.Text, g_LabelColor, "Battery");
        if (shown.Battery)
            DrawRight(right, [&](int start) { return DrawBattery(start, y, system); });
    }
    // alone, the frame rate doesn't need all of the width
    return { (IsFpsAlone(shown, settings) ? end : right) + g_Pad, EndLayout(y) };
}

static Point DrawBar(int left, int top, const Settings& settings, const HudData& data)
{
    const GameStats& stats = data.Game.Stats;
    const SystemStats& system = data.System;
    const Shown shown = GetShown(settings, data);
    const int row = top + g_Column * (g_Size.Unit - 4) / 2, bottom = row + g_RowHeight + (row - top), y = GetRowTextY(row, g_RowHeight);
    const int line = ToPixels(1);
    int x = left + g_Pad;
    const auto separate = [&]
    {
        if (x == left + g_Pad)
            return; // it's the first one
        DrawRect(x + g_Unit, row, line, g_RowHeight, SeparatorColor);
        x += 2 * g_Unit + line;
    };

    if (shown.Frames)
    {
        const Text fps("%u", stats.Fps);
        x = DrawText(x, y, g_Size.Label, TextColor, fps.Data);
        x = DrawText(x + g_Unit, y, g_Size.Text, g_LabelColor, "FPS");
        // the space for more digits is behind it. in front, it would look like too much padding
        if (!IsFpsAlone(shown, settings))
            x += (GetFpsDigits(data) - (int)strlen(fps.Data)) * GetLetterWidth(g_Size.Label);
        if (settings.Lows != Lows_Off)
            x = DrawLows(x + 2 * g_Unit, y, settings, data);
    }
    if (shown.Frames && settings.Graph)
    {
        separate();
        const int width = 12 * g_Unit;
        DrawGraph(x, row, width, g_RowHeight, data);
        x += width;
    }
    if (shown.Cpu && settings.CpuLoad == CpuLoad_EachCore)
    {
        separate();
        const int gap = g_Column, box = 3 * g_Letter + 2 * gap;
        x = DrawText(x, y, g_Size.Text, g_LabelColor, "CPU") + g_Unit;
        DrawCores(x, row, box, gap, true, stats);
        x += stats.CoreCount * (box + gap) - gap;
    }
    else if (shown.Cpu)
    {
        separate();
        x = DrawPercent(DrawText(x, y, g_Size.Text, g_LabelColor, "CPU"), y, GetOverallLoad(stats));
    }
    if (shown.Gpu)
    {
        separate();
        x = DrawPercent(DrawText(x, y, g_Size.Text, g_LabelColor, "GPU"), y, system.GpuLoad);
    }
    if (shown.Chip)
    {
        separate();
        x = DrawTemp(x, y, "Chip", system.ChipTemp, GetChipColor(system.ChipTemp));
    }
    if (shown.Board)
    {
        separate();
        x = DrawTemp(x, y, "Board", system.BoardTemp, TextColor);
    }
    if (shown.BatteryTemp)
    {
        separate();
        x = DrawTemp(x, y, "Battery", system.BatteryTemp, TextColor);
    }
    if (shown.Battery)
    {
        // it's clear what the icon is about after the temperature
        if (shown.BatteryTemp)
            x += 2 * g_Unit;
        else
            separate();
        x = DrawBattery(x, y, system);
    }
    return { x + g_Pad, bottom };
}

static Point DrawCompact(int left, int top, const Settings& settings, const HudData& data)
{
    const GameStats& stats = data.Game.Stats;
    const SystemStats& system = data.System;
    const Shown shown = GetShown(settings, data);
    const int width = RoundUp(13 * g_Letter, g_Column), x = left + g_Pad, right = x + width, text_height = GetTextHeight(g_Size.Text);
    int y = GetFirstRow(top, shown);
    const auto add = [&](const char* name, ImU32 color, const Text& value)
    {
        y += g_Gap + text_height;
        DrawText(x, y, g_Size.Text, g_LabelColor, name);
        DrawTextRight(right, y, g_Size.Text, color, value.Data);
    };

    if (shown.Frames)
    {
        DrawBigNumber(x, y, stats.Fps);
        DrawTextRight(right, y, g_Size.Text, g_LabelColor, "FPS");
    }
    if (shown.Frames && settings.Graph)
    {
        y += g_Gap;
        DrawGraph(x, y, width, g_RowHeight, data);
        y += g_RowHeight;
    }
    if (shown.Frames && settings.Lows == Lows_OnePercent)
        add("1% low", TextColor, GetFpsText(data.Summary.LowFps, 1));
    if (shown.Frames && settings.Lows == Lows_MinMax)
    {
        add("Min", TextColor, GetFpsText(data.Summary.MinFps, 1));
        add("Max", TextColor, GetFpsText(data.Summary.MaxFps, 1));
    }
    if (shown.Cpu && settings.CpuLoad == CpuLoad_EachCore)
    {
        // too narrow for numbers
        const int gap = g_Column, box = ((width - 3 * g_Letter - g_Unit + gap) / stats.CoreCount - gap) / g_Column * g_Column;
        y += g_Gap;
        DrawText(x, GetRowTextY(y, g_RowHeight), g_Size.Text, g_LabelColor, "CPU");
        DrawCores(right - stats.CoreCount * (box + gap) + gap, y, box, gap, false, stats);
        y += g_RowHeight;
    }
    else if (shown.Cpu)
        add("CPU", TextColor, Text("%d%%", GetOverallLoad(stats)));
    if (shown.Gpu)
        add("GPU", TextColor, Text("%d%%", system.GpuLoad));
    if (shown.Chip)
        add("Chip", GetChipColor(system.ChipTemp), Text("%d°", system.ChipTemp));
    if (shown.Board)
        add("Board", TextColor, Text("%d°", system.BoardTemp));
    if (shown.BatteryTemp)
        add("Battery", TextColor, Text("%d°", system.BatteryTemp));
    if (shown.Battery)
    {
        y += g_Gap + text_height;
        if (!shown.BatteryTemp)
            DrawText(x, y, g_Size.Text, g_LabelColor, "Battery");
        else
            DrawBatteryIcon(x, y, system);
        DrawTextRight(right, y, g_Size.Text, GetBatteryColor(system), Text("%d%%", system.BatteryCharge).Data);
    }
    return { right + g_Pad, EndLayout(y) };
}

static Point Draw(int x, int y, const Settings& settings, const HudData& data)
{
    g_LowestLetter = 0;
    switch (settings.Layout)
    {
    case Layout_Bar:     return DrawBar(x, y, settings, data);
    case Layout_Compact: return DrawCompact(x, y, settings, data);
    default:             return DrawPanel(x, y, settings, data);
    }
}

static void SetSize(const HudSize& size)
{
    g_Size = size;
    g_Unit = ToPixels(size.Unit);
    g_Letter = GetLetterWidth(size.Text);
    g_Pad = ToPixels(size.Unit + 2);
    g_Gap = ToPixels(size.Unit);
    g_RowHeight = ToPixels(2 * size.Unit + 6);
    g_Column = ToPixels(2);
}

HudRect Hud_Draw(const Settings& settings, const HudData& data)
{
    if (GetShown(settings, data) == Shown{})
        return {};
    const ImGuiIO& io = ImGui::GetIO();
    g_Scale = io.DisplayFramebufferScale.y;
    const int margin = ToPixels(Margin), screen_width = ToPixels(io.DisplaySize.x), screen_height = ToPixels(io.DisplaySize.y);
    // the gray is hard to read on top of a bright game, so it's lighter with less background than usual
    static constexpr int usual = Settings().Background, gray = 150, light = 230;
    g_LabelColor = IM_COL32(255, 255, 255, light - (light - gray) * std::min(settings.Background, usual) / usual);
    g_List = nullptr;
    Point size;
    // a bar with everything in it can be too wide in the largest size
    int index = settings.TextSize;
    do
    {
        SetSize(HudSizes[index]);
        size = Draw(0, 0, settings, data);
    } while (size.X > screen_width - 2 * margin && index-- > 0);

    const bool is_right = settings.Corner & 1, is_bottom = settings.Corner & 2;
    const int x = is_right ? screen_width - margin - size.X : margin;
    const int y = is_bottom ? screen_height - margin - size.Y : margin;

    g_List = ImGui::GetBackgroundDrawList();
    g_List->AddRectFilled(ImVec2(x / g_Scale, y / g_Scale), ImVec2((x + size.X) / g_Scale, (y + size.Y) / g_Scale),
        IM_COL32(12, 14, 20, settings.Background * 255 / 100), g_Size.Unit);
    // imgui would move texts to whole units
    const ImDrawFlags old_flags = g_List->Flags;
    g_List->Flags |= ImDrawFlags_TextNoPixelSnap;
    Draw(x, y, settings, data);
    g_List->Flags = old_flags;
    return { x, y, size.X, size.Y };
}
