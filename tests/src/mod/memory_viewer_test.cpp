// browses the memory of a small game with a controller. reading or writing what isn't mapped crashes this too

#include "nx2-imgui/memory_viewer.h"
#include "../../check.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "ui.h"
#include <string.h>
#include <string>
#include <sys/mman.h>
#include <utility>
#include <vector>

static u64 g_Ns = 1000000000;
u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
void Overlay_Log(const char*, ...) {}

// ---- the game

struct Region { u64 Page, Count; u32 Type, Perm; };
static constexpr u64 PageSize = 0x1000;
static std::vector<Region> g_Map =
{
    { 1, 1, MemType_CodeStatic, Perm_Rx }, { 2, 1, MemType_CodeStatic, Perm_R }, // rtld
    { 3, 2, MemType_CodeStatic, Perm_Rx }, { 5, 1, MemType_CodeStatic, Perm_Rx }, // main, with changed code
    { 6, 1, MemType_CodeStatic, Perm_R }, { 7, 1, MemType_CodeMutable, Perm_Rw },
    { 8, 1, MemType_CodeStatic, Perm_Rx }, { 9, 1, MemType_CodeMutable, Perm_Rw }, // sdk
    { 11, 2, MemType_Heap, Perm_Rw }, { 14, 1, MemType_Heap, Perm_Rw },
};
enum { Page_Main = 3, Page_MainConstants = 6, Page_MainData = 7, Page_Heap = 11, Page_OtherHeap = 14, Page_Modules = 16, Page_Count = 28 };
static char* g_Memory;

Result svcQueryMemory(MemoryInfo* out, u32*, u64 address)
{
    u64 start = 0, end = UINT64_MAX;
    for (const Region& region : g_Map)
    {
        const u64 region_start = (u64)g_Memory + region.Page * PageSize, region_end = region_start + region.Count * PageSize;
        if (address >= region_start && address < region_end)
        {
            *out = { region_start, region_end - region_start, region.Type, 0, region.Perm };
            return 0;
        }
        if (region_end <= address)
            start = std::max(start, region_end);
        else
            end = std::min(end, region_start);
    }
    *out = { start, end - start };
    return 0;
}

static void Protect(const Region& region)
{
    mprotect(g_Memory + region.Page * PageSize, region.Count * PageSize, (region.Perm & Perm_R ? PROT_READ : 0) | (region.Perm & Perm_W ? PROT_WRITE : 0));
}

static void StartGame()
{
    g_Memory = (char*)mmap(nullptr, Page_Count * PageSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    mprotect(g_Memory, Page_Count * PageSize, PROT_NONE);
    for (const Region& region : g_Map)
        Protect(region);
}

template <typename T> static T& At(int page, u64 offset = 0) { return *(T*)(g_Memory + page * PageSize + offset); }

// ---- the controller

static bool g_ShowsViewer = true;

static void DrawMenu()
{
    if (g_ShowsViewer)
        MemoryViewer_Draw();
}

static void Frame(u64 buttons)
{
    g_Ns += 16666667;
    Ui_Draw({ .Buttons = buttons }, { .Width = 1920, .Height = 1080 }, DrawMenu);
}

static void Press(u64 button, int count = 1)
{
    while (count-- > 0)
        for (int i = 0; i < 8; i++)
            Frame(i < 3 ? button : 0);
}

static bool IsTyping() { return ImGui::GetForegroundDrawList()->VtxBuffer.Size > 0; }

enum { Type_Hex, Type_Byte, Type_Short, Type_Int, Type_Float, Type_Pointer };
static int g_Type = Type_Hex;

// on the open keyboard, instead of the old text. from the key it starts on
static void Type(const char* text, bool is_hex)
{
    static constexpr const char* decimal[] = { "789-", "456.", "123", "0" };
    static constexpr const char* hex[] = { "789ab", "456cd", "123ef", "0" };
    const auto& rows = is_hex ? hex : decimal;
    if (*text == 0)
        Press(HidNpadButton_B);
    int x = 1, y = 1;
    for (; *text != 0; text++)
        for (int row = 0; row < 4; row++)
            if (const char* key = strchr(rows[row], *text))
            {
                const int to = key - rows[row];
                Press(row > y ? HidNpadButton_Down : HidNpadButton_Up, abs(row - y));
                Press(to > x ? HidNpadButton_Right : HidNpadButton_Left, abs(to - x));
                Press(HidNpadButton_A);
                x = to, y = row;
            }
}

static void Change(const char* text)
{
    Press(HidNpadButton_A);
    Check(IsTyping(), "a opens the keyboard");
    Type(text, g_Type == Type_Hex);
    Press(HidNpadButton_Plus);
    Check(!IsTyping(), "and it closes again");
}

static void GoTo(const void* address)
{
    MemoryViewer_GoTo(address);
    Press(0, 2);
}

// with the list, from the first value of the page
static void ChooseType(int type)
{
    Press(HidNpadButton_Up);
    Press(HidNpadButton_A);
    Press(type > g_Type ? HidNpadButton_Down : HidNpadButton_Up, abs(type - g_Type));
    Press(HidNpadButton_A);
    Press(HidNpadButton_Down);
    g_Type = type;
}

static void CheckChanges()
{
    u32* values = &At<u32>(Page_Heap, 0x100);
    values[0] = values[1] = values[2] = 0x11111111;
    GoTo(&values[1]);
    Change("2a");
    Check(values[0] == 0x11111111 && values[1] == 0x1111112A && values[2] == 0x11111111, "changes a byte in hex");
    GoTo(values);
    ChooseType(Type_Int);
    GoTo(&values[1]);
    Change("-5");
    Check(values[0] == 0x11111111 && (s32)values[1] == -5 && values[2] == 0x11111111, "changes 4 bytes");
    Press(HidNpadButton_A);
    values[1] = 7;
    Press(HidNpadButton_Minus);
    Check(!IsTyping() && values[1] == 7, "cancel doesn't write the old value back");
    Press(HidNpadButton_A);
    Type("", false);
    Press(HidNpadButton_Plus);
    Check(values[1] == 7, "no text changes nothing");

    GoTo(values);
    ChooseType(Type_Short);
    Change("70000");
    Check(values[0] == 0x1111FFFF, "a number that is too large becomes the largest one");

    ChooseType(Type_Float);
    float& number = At<float>(Page_Heap, 0x100);
    number = 0.1f + 0.2f;
    const float old = number;
    Press(HidNpadButton_A);
    Press(HidNpadButton_Plus);
    Check(number == old, "ok without a change keeps all digits");
    Change("2.5");
    Check(number == 2.5f, "changes a decimal number");
}

static void CheckPointers()
{
    u64* values = &At<u64>(Page_Heap, 0x200);
    values[0] = (u64)g_Memory; // nothing is there
    values[1] = (u64)&At<u8>(Page_MainData, 0x44);
    GoTo(values);
    ChooseType(Type_Pointer);
    Press(HidNpadButton_A);
    Check(!IsTyping(), "a pointer isn't changed");
    Press(HidNpadButton_Right);
    Press(HidNpadButton_A);
    ChooseType(Type_Int);
    Change("12");
    Check(At<u32>(Page_MainData, 0x40) == 12, "follows a pointer, but not one that leads nowhere");

    GoTo(values);
    ChooseType(Type_Pointer);
    Press(HidNpadButton_Right);
    Press(HidNpadButton_A);
    Press(HidNpadButton_B);
    values[1] = (u64)&At<u8>(Page_OtherHeap, 0x10);
    Press(HidNpadButton_A);
    ChooseType(Type_Int);
    Change("34");
    Check(At<u32>(Page_OtherHeap, 0x10) == 34, "b goes back to the pointer");
}

static void CheckReadOnly()
{
    GoTo(&At<u32>(Page_MainConstants));
    Press(HidNpadButton_A);
    Check(!IsTyping(), "constants can't be changed");
    Region& region = g_Map[std::size(g_Map) - 1];
    for (const u32 perm : { Perm_R, Perm_None })
    {
        GoTo(&At<u32>(Page_OtherHeap));
        Press(HidNpadButton_A);
        Type("5", false);
        region.Perm = perm;
        Protect(region);
        Press(HidNpadButton_Plus);
        Check(!IsTyping(), perm == Perm_R ? "the memory can become read-only while a value is typed" : "or it can be gone");
        region.Perm = Perm_Rw;
        Protect(region);
        Check(At<u32>(Page_OtherHeap) == 0, "then nothing is written");
    }
}

// from the first value to the place at the top
static void TypePlace(const char* text)
{
    Press(HidNpadButton_Up, 2);
    Press(HidNpadButton_Right);
    Press(HidNpadButton_A);
    Check(IsTyping(), "the place can be typed");
    Type(text, true);
    Press(HidNpadButton_Plus);
    Press(0, 2);
}

static void CheckPlaces()
{
    GoTo(&At<u32>(Page_Main));
    TypePlace("4010");
    Change("77");
    Check(At<u32>(Page_MainData, 0x10) == 77, "goes to an offset from main, also behind changed code");

    // address, rtld, main, sdk, heap
    GoTo(&At<u32>(Page_Main));
    Press(HidNpadButton_Up, 2);
    Press(HidNpadButton_A);
    Press(HidNpadButton_Down, 2);
    Press(HidNpadButton_A);
    Press(HidNpadButton_Down, 2);
    Change("78");
    Check(At<u32>(Page_Heap) == 78, "goes to the heap");
    Press(HidNpadButton_R);
    Change("79");
    Check(At<u32>(Page_Heap, 0x100) == 79, "r goes to the next page, and keeps the place in it");
    Press(HidNpadButton_L);
    Change("80");
    Check(At<u32>(Page_Heap) == 80, "l goes back");
}

static void CheckGaps()
{
    // over all of it
    GoTo(g_Memory);
    Press(HidNpadButton_R, Page_Count * PageSize / 0x100 + 2);
    Press(HidNpadButton_L, Page_Count * PageSize / 0x100 + 4);
    GoTo(nullptr);
    Press(HidNpadButton_L);
    Press(HidNpadButton_R);
    GoTo((void*)UINT64_MAX);
    Press(HidNpadButton_R);
    // no line starts in the last region
    GoTo(&At<u8>(Page_OtherHeap, PageSize - 1));
    Check(true, "shows places where nothing is");
    GoTo(&At<u32>(Page_Heap, 0x300));
    Change("81");
    Check(At<u32>(Page_Heap, 0x300) == 81, "and goes on");
}

static void CheckHidden()
{
    g_ShowsViewer = false;
    Press(0);
    MemoryViewer_GoTo(&At<u32>(Page_Heap, 0x400));
    Press(0);
    g_ShowsViewer = true;
    Press(0, 2);
    Change("82");
    Check(At<u32>(Page_Heap, 0x400) == 82, "can go to an address before it's shown");
}

// b closes a list, and must not also go back
static void CheckPopup()
{
    ChooseType(Type_Hex);
    u32* values = &At<u32>(Page_Heap, 0x500);
    GoTo(&At<u32>(Page_MainData));
    GoTo(values);
    Press(HidNpadButton_Up);
    Press(HidNpadButton_A);
    Press(HidNpadButton_B);
    Press(HidNpadButton_Down);
    Change("83");
    Check(At<u8>(Page_Heap, 0x500) == 0x83, "b only closes an open list");
}

// 11 with those of six mods
static void CheckManyAreas()
{
    for (int i = 0; i < 6; i++)
        Protect(g_Map.emplace_back(Region{ (u64)Page_Modules + 2 * i, 1, MemType_CodeStatic, Perm_Rx }));
    Press(0, 10); // it looks for new ones once a second
    GoTo(&At<u32>(Page_Main));
    Press(HidNpadButton_Up, 2);
    Press(HidNpadButton_A);
    const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
    Check(popups.Size == 1 && popups[0].Window->ScrollMax.y > 0, "the list of areas can be longer than what is shown");
    if (popups.Size != 1)
        return;
    const ImRect list = popups[0].Window->InnerRect;
    const auto touch = [&](float y, float distance)
    {
        for (int i = 0; i < 15; i++)
        {
            g_Ns += 16666667;
            Ui_Draw({ .Touching = i < 11, .TouchX = list.GetCenter().x, .TouchY = y - distance * ImMin(i, 10) / 10 }, { .Width = 1920, .Height = 1080 }, DrawMenu);
        }
    };
    touch(list.GetCenter().y, 150);
    Check(popups.Size == 1, "a finger that scrolls it chooses nothing");
    touch(list.Max.y - 20, 0);
    Check(popups.Size == 0, "a tap does");
    Press(HidNpadButton_Down, 3); // the first one shows the highlight again
    g_Type = Type_Hex;
    Change("84");
    Check(At<u8>(Page_Heap) == 0x84, "and goes to the heap at its end");
}

int main()
{
    StartGame();
    Ui_Init();
    Press(0, 2);
    Press(HidNpadButton_A);
    Check(!IsTyping(), "starts at the code of main");
    CheckChanges();
    CheckPointers();
    CheckReadOnly();
    CheckPlaces();
    CheckGaps();
    CheckHidden();
    CheckPopup();
    CheckManyAreas();
    return CheckResult();
}
