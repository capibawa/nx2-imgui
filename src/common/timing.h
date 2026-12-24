// how long pictures take
#pragma once
#include "imgui_internal.h"
#include "nx2-imgui/overlay.h"

struct Timing
{
    float Ui, Draw, Present; // ms
};

struct TimingSum
{
    Timing Sum, Max;
    int    Count;

    void Add(const Timing& t)
    {
        Sum = { Sum.Ui + t.Ui, Sum.Draw + t.Draw, Sum.Present + t.Present };
        Max = { ImMax(Max.Ui, t.Ui), ImMax(Max.Draw, t.Draw), ImMax(Max.Present, t.Present) };
        Count++;
    }
    Timing Average() const
    {
        const float n = (float)ImMax(Count, 1);
        return { Sum.Ui / n, Sum.Draw / n, Sum.Present / n };
    }
};

// of the last second, for the status
struct TimingSecond
{
    TimingSum Sum;
    u64       Start; // ms

    void Update(OverlayStatus& status, u64 now)
    {
        if (now - Start < 1000)
            return;
        const Timing average = Sum.Average();
        status.Redraws = Sum.Count * 1000.0f / (now - Start);
        status.UiMs = average.Ui;
        status.DrawMs = average.Draw;
        status.PresentMs = average.Present;
        *this = { .Start = now };
    }
};
