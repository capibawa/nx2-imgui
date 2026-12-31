// counts how often the game calls a function, and finds the functions that call it

#include "imgui.h"
#include "nx2-imgui/hooks.h"
#include "nx2-imgui/links.h"
#include "nx2-imgui/mod.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Function
{
    // OnCall uses these
    u64  Calls;
    u32* Caller; // where the last call returns to
    Hook Changed;

    const char* Name; // null for functions of the game itself, which only have an offset
    u8          Bytes[12];
    float       CallsPerSecond; // -1 until a second is over, and -2 before it starts
    u32*        CallerInGame;
    u64         LastCalls;
};

enum { MaxFunctions = 12 };
extern "C" { __attribute__((visibility("hidden"))) Function g_Functions[MaxFunctions]; }
static int    g_Count;
static void*  g_Next; // to add before the next picture
static double g_LastTime;
static char   g_Error[128];

// one for each function. a replacement usually is a function in c++ that calls Original, like the one in examples/mod/log.
// these don't know what the game's function takes and returns, so they only use the two registers that every function may change
asm(R"(
    .pushsection .text.OnCall, "ax"
    .balign 32
    .hidden OnCall
OnCall:
    .set i, 0
    .rept 12
    adrp x16, g_Functions + i * 80
    add  x16, x16, :lo12:g_Functions + i * 80
    str  x30, [x16, #8]
    mov  x17, #1
    stadd x17, [x16]
    ldr  x17, [x16, #32]
    br   x17
    nop
    .set i, i + 1
    .endr
    .popsection
)");
extern "C" __attribute__((visibility("hidden"))) const u8 OnCall[MaxFunctions][32];
static_assert(sizeof(Function) == 80 && offsetof(Function, Caller) == 8 && offsetof(Function, Changed.Original) == 32);

static void Add(void* code, const char* name)
{
    Function& function = g_Functions[g_Count];
    function = { .Changed = { code, (void*)OnCall[g_Count] }, .Name = name, .CallsPerSecond = -2 };
    // before the hook changes them. where the game can't read its code, it can't be hooked either
    MemoryInfo region;
    u32 page;
    if (R_SUCCEEDED(svcQueryMemory(&region, &page, (u64)code)) && (region.perm & Perm_R) != 0)
        memcpy(function.Bytes, code, sizeof(function.Bytes));
    if (R_SUCCEEDED(Hooks_Install(&function.Changed, 1)))
        g_Count++;
    else
        strlcpy(g_Error, Mod_GetLog(), sizeof(g_Error)); // main calls this too, so no printf
}

// functions with calls in them lower sp at their start, some of them twice
static bool LowersStack(u32 code)
{
    return (code & 0xFFC003E0) == 0xA98003E0 || (code & 0xFFC003E0) == 0x6D8003E0 || // stp x or d, [sp, #-n]!
           (code & 0xFFE00FE0) == 0xF8000FE0 || (code & 0xFFE00FE0) == 0xFC000FE0 || // str x or d, [sp, #-n]!
           (code & 0xFF8003FF) == 0xD10003FF;                                       // sub sp, sp, #n
}

// ret, br, b, brk
static bool EndsFunction(u32 code)
{
    return code == 0xD65F03C0 || (code & 0xFFFFFC1F) == 0xD61F0000 || (code & 0xFC000000) == 0x14000000 || (code & 0xFFE0001F) == 0xD4200000;
}

static Function* FindFunction(const void* code)
{
    for (int i = 0; i < g_Count; i++)
        if (g_Functions[i].Changed.Function == code)
            return &g_Functions[i];
    return nullptr;
}

static u32* FindStart(const MemoryInfo& main, u32* code)
{
    u32* start = nullptr;
    for (int i = 0; i < 0x4000 && (u64)code > main.addr && (start == nullptr || start - code < 16); i++)
    {
        code--;
        // its first instruction isn't the game's anymore
        if (FindFunction(code) != nullptr)
            return code;
        if (LowersStack(*code))
            start = code;
        else if (start != nullptr && EndsFunction(*code)) // the one before
            break;
    }
    return start;
}

static bool IsIn(const MemoryInfo& main, const void* code) { return (u64)code - main.addr < main.size; }

static void AddCaller(const MemoryInfo& main, const Function& function)
{
    if (function.CallerInGame == nullptr)
    {
        snprintf(g_Error, sizeof(g_Error), "Only other modules call it, like the SDK");
        return;
    }
    if ((main.perm & Perm_R) == 0)
    {
        snprintf(g_Error, sizeof(g_Error), "The game can't read its own code");
        return;
    }
    u32* start = FindStart(main, function.CallerInGame);
    if (start == nullptr)
        snprintf(g_Error, sizeof(g_Error), "Can't find the start of the function that calls it");
    else if (FindFunction(start) != nullptr)
        snprintf(g_Error, sizeof(g_Error), "main + %lX calls it, and is in the list already", (unsigned long)((u64)start - main.addr));
    else
        g_Next = start;
}

static void Update(const MemoryInfo& main)
{
    const double time = ImGui::GetTime();
    const bool is_next = time - g_LastTime >= 1;
    for (Function& function : g_Functions)
    {
        // the sdk calls its own functions too
        u32* caller = __atomic_load_n(&function.Caller, __ATOMIC_RELAXED);
        if (IsIn(main, caller))
            function.CallerInGame = caller;
        if (!is_next)
            continue;
        const u64 calls = __atomic_load_n(&function.Calls, __ATOMIC_RELAXED);
        function.CallsPerSecond = function.CallsPerSecond == -2 ? -1 : (float)((calls - function.LastCalls) / (time - g_LastTime));
        function.LastCalls = calls;
    }
    if (is_next)
        g_LastTime = time;
}

// without the calls from before
static void OpenMenu()
{
    g_LastTime = ImGui::GetTime();
    for (Function& function : g_Functions)
    {
        function.LastCalls = __atomic_load_n(&function.Calls, __ATOMIC_RELAXED);
        function.CallsPerSecond = -1;
    }
}

static constexpr float ButtonWidth = 130;

static void DrawFunction(const MemoryInfo& main, Function& function)
{
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    if (function.Name != nullptr)
        ImGui::TextUnformatted(function.Name);
    else
        ImGui::Text("main + %lX", (unsigned long)((u64)function.Changed.Function - main.addr));
    ImGui::TableNextColumn();
    for (const u8 byte : function.Bytes)
    {
        ImGui::TextDisabled("%02X", byte);
        ImGui::SameLine();
    }
    ImGui::TableNextColumn();
    char calls[16] = "...";
    if (function.CallsPerSecond >= 0)
        snprintf(calls, sizeof(calls), "%.0f", function.CallsPerSecond);
    Theme::TextRight(calls);
    ImGui::TableNextColumn();
    ImGui::BeginDisabled(__atomic_load_n(&function.Caller, __ATOMIC_RELAXED) == nullptr || g_Count == MaxFunctions);
    if (Theme::Button("Add caller", ImVec2(ButtonWidth, 0)))
    {
        g_Error[0] = 0;
        AddCaller(main, function);
    }
    ImGui::EndDisabled();
}

// "1234" is an offset, and "FD 7B BE A9" are bytes
static void AddText(const char* text)
{
    char* end;
    const u64 offset = strtoull(text, &end, 16);
    g_Next = *end == 0 ? Code_At(offset, 0) : Code_Find(text);
    snprintf(g_Error, sizeof(g_Error), "%s", g_Next == nullptr ? Mod_GetLog() : "");
    if (g_Next != nullptr && FindFunction(g_Next) != nullptr)
    {
        snprintf(g_Error, sizeof(g_Error), "main + %lX is in the list already", (unsigned long)((u64)g_Next - Code_GetMain().addr));
        g_Next = nullptr;
    }
}

static void DrawMenu()
{
    static const MemoryInfo main = Code_GetMain();
    // this uses the game's functions, so it comes before imgui's
    if (g_Next != nullptr)
        Add(g_Next, nullptr);
    g_Next = nullptr;
    Update(main);
    ImGui::SetNextWindowPos(ImVec2(16, 16), ImGuiCond_Once);
    Theme::BeginWindow("Function Calls");
    static float width;
    ImGui::PushStyleVarY(ImGuiStyleVar_FramePadding, 6); // or a full list is higher than the screen
    if (Theme::BeginTable("functions", 4))
    {
        ImGui::TableSetupColumn("Function", ImGuiTableColumnFlags_WidthFixed, 190);
        ImGui::TableSetupColumn("First bytes", ImGuiTableColumnFlags_WidthFixed, 400);
        ImGui::TableSetupColumn("Calls per second", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("##caller", ImGuiTableColumnFlags_WidthFixed, ButtonWidth);
        Theme::TableHeader();
        for (int i = 0; i < g_Count; i++)
        {
            ImGui::PushID(i);
            DrawFunction(main, g_Functions[i]);
            ImGui::PopID();
        }
        Theme::EndTable();
        width = ImGui::GetItemRectSize().x;
    }
    ImGui::PopStyleVar();
    ImGui::Spacing();
    static char text[128];
    ImGui::BeginDisabled(g_Count == MaxFunctions);
    ImGui::SetNextItemWidth(width - ButtonWidth - ImGui::GetStyle().ItemSpacing.x);
    ImGui::InputTextWithHint("##Function", "Offset from main or first bytes, like FD 7B BE A9", text, sizeof(text));
    ImGui::SameLine();
    ImGui::BeginDisabled(text[0] == 0);
    if (Theme::Button("Add", ImVec2(ButtonWidth, 0)))
        AddText(text);
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (g_Error[0] != 0)
        Theme::TextColored(Theme::ErrorColor, "%s", g_Error);
    Theme::EndWindow();
}

int main()
{
    // of the sdk. every game calls it
    if (void* function = Links_Find("_ZN2nn2os13GetSystemTickEv"))
        Add(function, "GetSystemTick");
    return Overlay_Run({ .OnDrawMenu = DrawMenu, .OnOpenMenu = OpenMenu });
}
