// logs on many threads at once, and scrolls through it in the window

#include "../../../src/mod/log.h"
#include "../../check.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "nx2-imgui/mod.h"
#include "ui.h"
#include <algorithm>
#include <atomic>
#include <math.h>
#include <string.h>
#include <string>
#include <thread>
#include <vector>

static std::atomic<u64> g_Ns = 1000000000;
u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }

static u64 g_Position; // of the lines that were read here

static std::string ReadText()
{
    LogLine line;
    return Log_Read(g_Position, line) ? line.Text : "(nothing)";
}

static void SkipToEnd()
{
    LogLine line;
    while (Log_Read(g_Position, line)) {}
}

static void TestText()
{
    Check(Log_GetLast()[0] == 0 && ReadText() == "(nothing)", "is empty at first");
    Overlay_Log("%s: %5.2f %g 0x%x %lu %p", "a", M_PI, 1e-7, 0xABCu, ~0ul, (void*)0x1234);
    LogLine line;
    Check(Log_Read(g_Position, line) && line.Ns == g_Ns && strcmp(line.Text, "a:  3.14 1e-07 0xabc 18446744073709551615 0x1234") == 0, "writes numbers like printf");
    Check(strcmp(Log_GetLast(), line.Text) == 0 && ReadText() == "(nothing)", "each line comes once");

    Overlay_Log("one\ntwo\n\n");
    Check(ReadText() == "one two", "has no line breaks");
    Overlay_Log("\n");
    Check(ReadText() == "", "and can be empty");
    const std::string fits(sizeof(LogLine::Text) - 1, 'x');
    Overlay_Log("%s", fits.c_str());
    Check(ReadText() == fits, "a long line fits");
    Overlay_Log("%sy", fits.c_str());
    Check(ReadText() == fits.substr(3) + "...", "a longer one shows that it was cut off");
    Overlay_Log("%s\u3042xx", fits.substr(4).c_str());
    Check(ReadText() == fits.substr(4) + "...", "but not in the middle of a letter");
}

static void TestOldLines()
{
    for (u64 i = 0; i < MaxLogLines + 10; i++)
        Overlay_Log("%d", (int)i);
    u64 other = g_Position;
    LogLine line;
    Check(ReadText() == "10" && ReadText() == "11", "new lines replace the oldest");
    Check(Log_Read(other, line) && strcmp(line.Text, "10") == 0, "readers don't change what others get");
    int count = 2;
    while (Log_Read(g_Position, line))
        count++;
    Check(count == MaxLogLines && atoi(line.Text) == (int)MaxLogLines + 9, "and all others are still there");
}

static void TestThreads()
{
    static constexpr int thread_count = 6, line_count = 30000;
    std::atomic<int> running = thread_count;
    const u64 first = g_Position;
    std::vector<std::thread> threads;
    for (int t = 0; t < thread_count; t++)
        threads.emplace_back([&, t]
        {
            for (int i = 0; i < line_count; i++)
                Overlay_Log("%d %d %.1f %s", t, i, i / 2.0, std::string(i % 50, 'a' + t).c_str());
            running--;
        });

    bool is_whole = true, is_ordered = true;
    int last[thread_count], count = 0;
    std::fill_n(last, thread_count, -1);
    while (true)
    {
        const bool is_over = running == 0;
        LogLine line;
        while (Log_Read(g_Position, line))
        {
            int t = -1, i = -1;
            sscanf(line.Text, "%d %d", &t, &i);
            char wanted[128];
            snprintf(wanted, sizeof(wanted), "%d %d %.1f %s", t, i, i / 2.0, std::string(i < 0 ? 0 : i % 50, 'a' + t).c_str());
            is_whole &= strcmp(line.Text, wanted) == 0;
            if (t < 0 || t >= thread_count)
                continue;
            is_ordered &= i > last[t];
            last[t] = i;
            count++;
        }
        if (is_over)
            break;
    }
    for (std::thread& thread : threads)
        thread.join();
    Check(is_whole && count >= (int)MaxLogLines, "no line gets mixed up with that of another thread");
    Check(is_ordered, "the lines of a thread stay in order");
    Check(g_Position - first >= thread_count * line_count && std::count(last, last + thread_count, line_count - 1) > 0, "and the last one comes too");
}

// ---- the window

static void Frame(const InputState& in = {})
{
    g_Ns += 16666667;
    Ui_Draw(in, { .Width = 1920, .Height = 1080 }, [] { Mod_ShowLogWindow(); });
}

static void Press(u64 buttons)
{
    for (int i = 0; i < 3; i++)
        Frame({ .Buttons = buttons });
    for (int i = 0; i < 5; i++)
        Frame();
}

static void AddLines(int count)
{
    while (count-- > 0)
        Overlay_Log("line");
    for (int i = 0; i < 3; i++)
        Frame();
}

static const ImGuiWindow& GetList()
{
    for (const ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
        if (strstr(window->Name, "/lines") != nullptr)
            return *window;
    abort();
}

static float GetRowHeight() { return ImGui::GetFontSize() + 8; }
// new lines come with each picture. returns how far the ones in view moved, at most
static float PlayBusyFrames(int count, const InputState& in = {})
{
    static constexpr int lines = 3;
    float moved = 0;
    while (count-- > 0)
    {
        const float y = GetList().Scroll.y;
        for (int i = 0; i < lines; i++)
            Overlay_Log("line");
        Frame(in);
        moved = std::max(moved, fabsf(GetList().Scroll.y - (y - lines * GetRowHeight())));
    }
    return moved;
}

static int CountRows() { return (int)((GetList().ContentSize.y + 8) / GetRowHeight() + 0.5f); }
static bool IsAtEnd() { return GetList().ScrollMax.y > 0 && GetList().Scroll.y == GetList().ScrollMax.y; }

static void TestWindow()
{
    Ui_Init();
    AddLines(MaxLogLines); // threads that were too slow left some out
    Check(CountRows() == MaxLogLines && IsAtEnd(), "shows all lines, and the newest first");
    AddLines(100);
    Check(CountRows() == MaxLogLines && IsAtEnd(), "goes on with new ones");

    // from the filter to the list, and into it
    Press(HidNpadButton_Down);
    Press(HidNpadButton_A);
    for (int i = 0; i < 20; i++)
        Frame({ .StickR = { 0, JOYSTICK_MAX } });
    Frame();
    const float y = GetList().Scroll.y;
    Check(y < GetList().ScrollMax.y - 100, "the stick scrolls up");
    Check(PlayBusyFrames(10) < 1, "then the lines in view stay there, also when old ones go");
    for (int i = 0; i < 80; i++)
        Frame({ .StickR = { 0, -JOYSTICK_MAX } });
    AddLines(10);
    Check(IsAtEnd(), "and back at the end, it goes on again");
    PlayBusyFrames(20, { .StickR = { 0, JOYSTICK_MAX } });
    Check(!IsAtEnd() && PlayBusyFrames(5) < 1, "scrolling up also works while new lines come");

    Press(HidNpadButton_B);
    Press(HidNpadButton_Up);
    Press(HidNpadButton_Left);
    Press(HidNpadButton_Right); // auto-scroll
    Press(HidNpadButton_A);
    Check(IsAtEnd() && PlayBusyFrames(5) > 50 && IsAtEnd(), "the switch goes back to the end");
    PlayBusyFrames(5, { .Buttons = HidNpadButton_A });
    Check(PlayBusyFrames(5) < 1, "and stops there too");
    Press(HidNpadButton_A);

    // the next lines are at the top of the memory again
    Overlay_Log("a word with w");
    AddLines(5);
    Press(HidNpadButton_Left);
    Press(HidNpadButton_A); // the keyboard starts at w
    Press(HidNpadButton_A);
    Press(HidNpadButton_Plus);
    Check(CountRows() == 1, "the filter only shows lines with its text");
    AddLines(MaxLogLines - 6);
    Check(CountRows() == 1, "as long as they are there");
    AddLines(1);
    Overlay_Log("wow");
    Overlay_Log("two");
    AddLines(0);
    Check(CountRows() == 2, "and new ones too");
    Press(HidNpadButton_Right);
    Press(HidNpadButton_A);
    Check(CountRows() == MaxLogLines && IsAtEnd(), "without it, all are back and the newest is in view");

    Press(HidNpadButton_Right);
    Press(HidNpadButton_Right);
    Press(HidNpadButton_A);
    Check(CountRows() <= 1 && GetList().ScrollMax.y == 0, "clears it");
    AddLines(3);
    Check(CountRows() == 3, "and starts again");
}

static void TestFinger()
{
    const auto drag = [](ImVec2 distance, bool is_busy)
    {
        const ImVec2 middle = GetList().InnerRect.GetCenter();
        for (int i = 0; i <= 10; i++)
        {
            const InputState in = { .Touching = i < 10, .TouchX = middle.x + distance.x * ImMin(i, 9) / 9, .TouchY = middle.y + distance.y * ImMin(i, 9) / 9 };
            if (is_busy)
                PlayBusyFrames(1, in);
            else
                Frame(in);
        }
    };
    AddLines(MaxLogLines);
    const bool was_at_end = IsAtEnd();
    const ImVec2 pos = GetList().RootWindow->Pos;
    drag(ImVec2(0, 150), true);
    Check(was_at_end && !IsAtEnd() && PlayBusyFrames(5) < 1, "a finger scrolls up by the text, also while new lines come");
    Check(GetList().RootWindow->Pos.y == pos.y, "without moving the window");
    for (int i = 0; i < 10; i++)
        drag(ImVec2(0, -200), false);
    AddLines(10);
    Check(IsAtEnd(), "and it goes on again at the end");
    Overlay_Log("%s", std::string(150, 'x').c_str());
    AddLines(0);
    drag(ImVec2(-150, 0), false);
    Check(GetList().Scroll.x > 100 && IsAtEnd(), "a long line can be dragged to the side");
}

int main()
{
    TestText();
    TestOldLines();
    TestThreads();
    SkipToEnd();
    TestWindow();
    TestFinger();
    return CheckResult();
}
