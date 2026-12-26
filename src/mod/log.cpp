#include "log.h"
#include "../common/clock.h"
#include "nx2-imgui/overlay.h"
#include <atomic>
#include <stdarg.h>
#include <string.h>
// newlib's printf needs malloc for floats, has no locks here, and changes x18
#define STB_SPRINTF_IMPLEMENTATION
#include "stb_sprintf.h"

struct Slot
{
    std::atomic<u64> State;   // of line n: n * 2 + 1 while a thread writes it, and n * 2 + 2 after that
    std::atomic<u64> Skipped; // n + 1 for a line that nobody will write
    LogLine          Line = {};
};

static constinit Slot   g_Slots[MaxLogLines]; // static constructors can log too. line n is in slot n % MaxLogLines
static std::atomic<u64> g_Next;

static u64 GetWritten(u64 number) { return number * 2 + 2; }

// a reader can copy a line while it's replaced, and only notices that afterwards
static void CopyLine(LogLine& to, const LogLine& from)
{
    static_assert(sizeof(LogLine) % sizeof(u64) == 0);
    for (size_t i = 0; i < sizeof(LogLine) / sizeof(u64); i++)
        __atomic_store_n((u64*)&to + i, __atomic_load_n((const u64*)&from + i, __ATOMIC_RELAXED), __ATOMIC_RELAXED);
}

static void WriteText(char (&out)[sizeof(LogLine::Text)], const char* fmt, va_list args)
{
    const int length = stbsp_vsnprintf(out, sizeof(out), fmt, args);
    if (length >= (int)sizeof(out))
    {
        char* end = out + sizeof(out) - sizeof("...");
        // not in the middle of a letter
        while (end > out && (*end & 0xC0) == 0x80)
            end--;
        memcpy(end, "...", sizeof("..."));
    }
    // each has one line in the window
    size_t size = strlen(out);
    while (size > 0 && out[size - 1] == '\n')
        out[--size] = 0;
    for (char* c = out; *c != 0; c++)
        if (*c == '\n')
            *c = ' ';
}

// skips a slot if another thread still writes the old line in it. waiting for that one could take forever, if it has a
// lower priority
static Slot& TakeSlot(u64& number)
{
    while (true)
    {
        number = g_Next++;
        Slot& slot = g_Slots[number % MaxLogLines];
        u64 state = slot.State;
        const bool is_free = state % 2 == 0 && state < GetWritten(number);
        if (is_free && slot.State.compare_exchange_strong(state, GetWritten(number) - 1))
            return slot;
        // not over a later one, if this thread was stopped here for long
        u64 skipped = slot.Skipped;
        while (skipped < number + 1 && !slot.Skipped.compare_exchange_weak(skipped, number + 1)) {}
    }
}

void Overlay_Log(const char* fmt, ...)
{
    LogLine line = { .Ns = NowNs() };
    va_list args;
    va_start(args, fmt);
    WriteText(line.Text, fmt, args);
    va_end(args);

    u64 number;
    Slot& slot = TakeSlot(number);
    std::atomic_thread_fence(std::memory_order_release);
    CopyLine(slot.Line, line);
    slot.State = GetWritten(number);
}

const char* Log_GetLast()
{
    const u64 end = g_Next;
    for (u64 number = end; number > 0 && end - number < MaxLogLines; number--)
    {
        const Slot& slot = g_Slots[(number - 1) % MaxLogLines];
        if (slot.State == GetWritten(number - 1))
            return slot.Line.Text;
    }
    return "";
}

bool Log_Read(u64& position, LogLine& out)
{
    while (true)
    {
        const u64 end = g_Next;
        if (end - position > MaxLogLines)
            position = end - MaxLogLines;
        const Slot& slot = g_Slots[position % MaxLogLines];
        const u64 state = slot.State;
        if (state < GetWritten(position) && slot.Skipped != position + 1)
            return false;
        position++;
        if (state != GetWritten(position - 1))
            continue;
        CopyLine(out, slot.Line);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (slot.State.load(std::memory_order_relaxed) == state)
            return true;
        // it was replaced just now
    }
}
