#include "nx2-imgui/memory_viewer.h"
#include "../common/clock.h"
#include "nx2-imgui/theme/controls.h"
#include <switch.h>
#include <algorithm>
#include <cmath>
#include <stdlib.h>
#include <utility>
#include <vector>

static constexpr float Width = 700, AreaWidth = 150, TypeWidth = 190, ButtonWidth = 96;
static constexpr float LineHeight = 26, AddressWidth = 116, ByteWidth = 26, LettersWidth = 156, CellPadding = 8;
static constexpr u64 LineSize = 16, LineCount = 16, PageSize = LineCount * LineSize, LastPage = (1ull << 48) - PageSize;
static constexpr u64 ScanIntervalMs = 1000;
static constexpr size_t MaxPlaces = 32;

static constexpr struct
{
    const char*         Name;
    ImGuiDataType       Type;
    u64                 Size;
    const char*         Format;
    ImGuiInputTextFlags Flags;
} Types[] =
{
    { "Hex and text", ImGuiDataType_U8,    1, "%02X", ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase },
    { "1 byte",       ImGuiDataType_U8,    1, "%u",   ImGuiInputTextFlags_CharsDecimal },
    { "2 bytes",      ImGuiDataType_U16,   2, "%u",   ImGuiInputTextFlags_CharsDecimal },
    { "4 bytes",      ImGuiDataType_S32,   4, "%d",   ImGuiInputTextFlags_CharsDecimal },
    { "Float",        ImGuiDataType_Float, 4, "%g",   ImGuiInputTextFlags_CharsScientific },
    { "Pointer",      ImGuiDataType_U64,   8, "%llX", 0 },
};
enum { Type_Hex = 0 };

// a module or the heap. addresses in it are shown from its start
struct Area
{
    char Name[16];
    u64  Start, End;
    bool Contains(u64 address) const { return address >= Start && address < End; }
};
static constexpr Area Everything = { "Address", 0, UINT64_MAX };

struct Place { u64 Page, Target; };

static struct
{
    std::vector<Area>  Areas = { Everything };
    u64                ScannedAt;
    int                AreaIndex; // in the list above
    int                Type = Type_Hex;
    u64                Page; // the first address that is shown
    u64                Target; // where it went last. it has a mark
    bool               IsOpened, FocusTarget;
    bool               HadFocus; // in the last picture
    std::vector<Place> Places; // to go back to
    u64                Edited; // the address of the value that is typed
    MemoryInfo         Region; // the last one that was asked for in this picture
} g_Viewer;

// ---- the game's memory

static bool Query(u64 address, MemoryInfo* out)
{
    u32 page;
    return R_SUCCEEDED(svcQueryMemory(out, &page, address)) && address - out->addr < out->size;
}

// the game stops at an address that isn't mapped, so ask first
static bool CanUse(u64 address, u64 size, u32 permission)
{
    MemoryInfo& region = g_Viewer.Region;
    if (address - region.addr >= region.size && !Query(address, &region))
        region = {};
    return address - region.addr < region.size && size <= region.addr + region.size - address && (region.perm & permission) == permission;
}

static void Write(u64 address, u64 value, u64 size)
{
    g_Viewer.Region = {}; // it was typed for a while
    if (!CanUse(address, size, Perm_Rw))
        return;
    // the game must not see half of it
    if (size == 1)
        *(volatile u8*)address = value;
    else if (size == 2)
        *(volatile u16*)address = value;
    else
        *(volatile u32*)address = value;
}

// the loader is the first module, then come the game's own code, those of mods, and the sdk
static std::vector<Area> FindAreas()
{
    std::vector<Area> areas = { Everything };
    Area heap = { "heap" };
    MemoryInfo region;
    u64 code_end = 0;
    for (u64 address = 0; Query(address, &region); address = region.addr + region.size)
    {
        const u64 end = region.addr + region.size;
        const bool is_module = region.type == MemType_CodeStatic || region.type == MemType_CodeMutable;
        if (region.type == MemType_CodeStatic && region.perm & Perm_X)
        {
            // changed code can be a region of its own
            if (region.addr != code_end)
                areas.push_back({ "", region.addr, end });
            code_end = end;
        }
        if (is_module && areas.size() > 1 && areas.back().End == region.addr)
            areas.back().End = end;
        if (region.type == MemType_Heap && (heap.End == 0 || heap.End == region.addr))
        {
            heap.Start = heap.End == 0 ? region.addr : heap.Start;
            heap.End = end;
        }
        if (end <= address)
            break;
    }
    const size_t last = areas.size() - 1;
    for (size_t i = 1; i <= last; i++)
    {
        if (i <= 2 || i == last)
            strcpy(areas[i].Name, i == 1 ? "rtld" : i == 2 ? "main" : "sdk");
        else
            snprintf(areas[i].Name, sizeof(areas[i].Name), "module %d", (int)i);
    }
    if (heap.End != 0)
        areas.push_back(heap);
    return areas;
}

static int FindArea(u64 address)
{
    const auto& areas = g_Viewer.Areas;
    const auto area = std::find_if(areas.begin() + 1, areas.end(), [=](const Area& area) { return area.Contains(address); });
    return area != areas.end() ? (int)(area - areas.begin()) : 0;
}

static void UpdateAreas()
{
    auto& g = g_Viewer;
    const u64 now = NowMs();
    if (g.ScannedAt != 0 && now < g.ScannedAt + ScanIntervalMs)
        return;
    g.ScannedAt = now;
    g.Areas = FindAreas();
    // the heap can be new, or gone
    if (g.AreaIndex >= (int)g.Areas.size() || !g.Areas[g.AreaIndex].Contains(g.Page))
        g.AreaIndex = FindArea(g.Page);
}

// ---- moving around

static void SetPage(u64 page)
{
    auto& g = g_Viewer;
    g.Page = page;
    if (!g.Areas[g.AreaIndex].Contains(page))
        g.AreaIndex = FindArea(page);
}

static void GoTo(u64 address)
{
    auto& g = g_Viewer;
    if (g.IsOpened)
        g.Places.push_back({ g.Page, g.Target });
    if (g.Places.size() > MaxPlaces)
        g.Places.erase(g.Places.begin());
    g.IsOpened = true;
    g.Target = address;
    SetPage(std::min(address / LineSize * LineSize, LastPage));
}

static void GoBack()
{
    auto& g = g_Viewer;
    const Place place = g.Places.back();
    g.Places.pop_back();
    g.Target = place.Target;
    SetPage(place.Page);
}

void MemoryViewer_GoTo(const void* address)
{
    UpdateAreas();
    GoTo((u64)address);
    g_Viewer.AreaIndex = FindArea(g_Viewer.Page);
    g_Viewer.FocusTarget = true;
}

// ---- the window

static void GetPlaceText(u64 address, char* out, size_t size)
{
    const Area& area = g_Viewer.Areas[FindArea(address)];
    if (area.Start == 0)
        snprintf(out, size, "%lX", (unsigned long)address);
    else
        snprintf(out, size, "%s + %lX", area.Name, (unsigned long)(address - area.Start));
}

static void DrawPlace(bool has_focus)
{
    auto& g = g_Viewer;
    int area = g.AreaIndex;
    ImGui::SetNextItemWidth(AreaWidth);
    Theme::Choice("##area", &area, (int)g.Areas.size(), [](int i) { return g_Viewer.Areas[i].Name; });
    if (area != g.AreaIndex && area != 0)
        GoTo(g.Areas[area].Start);
    g.AreaIndex = area;

    char text[20];
    const u64 start = g.Areas[g.AreaIndex].Start;
    snprintf(text, sizeof(text), "%lX", (unsigned long)(g.Page - start));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(Width - AreaWidth - ButtonWidth - 2 * Theme::Gap);
    const ImGuiInputTextFlags flags = ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue;
    // its name is shown by the keyboard
    if (ImGui::InputText(g.AreaIndex == 0 ? "##Address" : "##Offset", text, sizeof(text), flags) && text[0] != 0)
    {
        GoTo(start + strtoull(text, nullptr, 16));
        g.FocusTarget = true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(g.Places.empty());
    const bool goes_back = Theme::IconButton("Back", ImGuiKey_GamepadFaceDown, ImVec2(ButtonWidth, 0));
    ImGui::EndDisabled();
    if (goes_back || (has_focus && !g.Places.empty() && ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false)))
    {
        GoBack();
        g.FocusTarget = true;
    }
}

static void DrawPageButtons(bool has_focus)
{
    auto& g = g_Viewer;
    ImGui::SetNextItemWidth(TypeWidth);
    Theme::Choice("##type", &g.Type, IM_COUNTOF(Types), [](int i) { return Types[i].Name; });
    ImGui::SameLine(ImGui::GetCursorStartPos().x + Width - 2 * ButtonWidth - Theme::Gap);
    if (Theme::IconButton("Up", ImGuiKey_GamepadL1, ImVec2(ButtonWidth, 0)) || (has_focus && ImGui::IsKeyPressed(ImGuiKey_GamepadL1)))
        SetPage(g.Page > PageSize ? g.Page - PageSize : 0);
    ImGui::SameLine();
    if (Theme::IconButton("Down", ImGuiKey_GamepadR1, ImVec2(ButtonWidth, 0)) || (has_focus && ImGui::IsKeyPressed(ImGuiKey_GamepadR1)))
        SetPage(std::min(g.Page + PageSize, LastPage));
}

static void FormatValue(int type, const void* value, char* out, size_t size)
{
    if (Types[type].Type != ImGuiDataType_Float)
    {
        ImGui::DataTypeFormatString(out, size, Types[type].Type, value, Types[type].Format);
        return;
    }
    // as short as possible, but it has to be the same number again when it's typed
    const float number = *(const float*)value;
    for (int digits = 6; digits <= 9; digits++)
    {
        snprintf(out, size, "%.*g", digits, number);
        if (strtof(out, nullptr) == number)
            break;
    }
}

// the others would be hard to find between zeros, and what isn't a decimal number or a pointer
static bool IsLikely(int type, u64 value)
{
    float number;
    memcpy(&number, &value, sizeof(number));
    switch (Types[type].Type)
    {
    case ImGuiDataType_Float: return std::isnormal(number);
    case ImGuiDataType_U64:   return CanUse(value, 1, Perm_R);
    default:                  return value != 0;
    }
}

// returns whether a pointer was pressed that leads somewhere
static bool DrawValue(int index, u64 address, u64 value, ImVec2 size)
{
    auto& g = g_Viewer;
    const auto& type = Types[g.Type];
    const bool is_pointer = type.Type == ImGuiDataType_U64, is_likely = IsLikely(g.Type, value);
    const ImVec2 pos = ImGui::GetCursorScreenPos(), end(pos.x + size.x, pos.y + size.y);
    if (g.Target >= address && g.Target - address < type.Size)
        ImGui::GetWindowDrawList()->AddRect(pos, end, Theme::DimColor, ImGui::GetStyle().SelectableRounding, 2 * Theme::GetPixelSize());
    // the keyboard shows the address, but the id is the same on each page, so that the highlight stays
    char label[40], text[32];
    snprintf(label, sizeof(label), "##%lX###%d", (unsigned long)address, index);
    FormatValue(g.Type, &value, text, sizeof(text));

    const ImGuiID id = ImGui::GetID(label);
    const ImRect rect(pos, end);
    bool is_edited = ImGui::TempInputIsActive(id), is_pressed = false;
    if (is_edited)
    {
        ImGui::ItemSize(size);
        ImGui::ItemAdd(rect, id);
    }
    else
        is_pressed = ImGui::Selectable(label, false, ImGuiSelectableFlags_None, size);
    if (g.FocusTarget && g.Target >= address && g.Target - address < type.Size)
    {
        ImGui::GetCurrentContext()->NavId = 0; // or a value below it keeps it
        ImGui::FocusItem();
        g.FocusTarget = false;
    }
    if (is_pressed && !is_pointer && CanUse(address, type.Size, Perm_Rw))
    {
        g.Edited = address;
        is_edited = true;
    }
    if (is_edited)
    {
        const int digits = g.Type == Type_Hex ? 3 : sizeof(text);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, (LineHeight - Theme::SmallTextSize) / 2)); // or it's higher than its line
        const bool is_done = ImGui::TempInputText(rect, id, label, text, digits, type.Flags | ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::PopStyleVar();
        if (is_done)
        {
            ImGui::DataTypeApplyFromText(text, type.Type, &value, type.Format);
            Write(g.Edited, value, type.Size);
        }
        return false;
    }
    ImGui::PushStyleColor(ImGuiCol_Text, is_likely ? Theme::TextColor : Theme::DimColor);
    ImGui::RenderTextClipped(pos, ImVec2(end.x - (type.Size == 1 ? 0 : CellPadding), end.y), text, nullptr, nullptr, ImVec2(type.Size == 1 ? 0.5f : 1, 0.5f));
    ImGui::PopStyleColor();
    return is_pressed && is_pointer && is_likely;
}

static void DrawLetters(ImVec2 pos, const u8* bytes)
{
    char text[LineSize + 1] = {};
    for (u64 i = 0; i < LineSize; i++)
        text[i] = bytes[i] >= ' ' && bytes[i] <= '~' ? bytes[i] : '.';
    ImGui::GetWindowDrawList()->AddText(pos, Theme::DimColor, text);
}

// below the values, for the one that has the focus
static void DrawStatus(u64 address)
{
    char text[40];
    GetPlaceText(address, text, sizeof(text));
    ImGui::Dummy(ImVec2(Width, LineHeight));
    const ImVec2 pos = ImGui::GetItemRectMin(), end = ImGui::GetItemRectMax();
    ImGui::PushStyleColor(ImGuiCol_Text, Theme::DimColor);
    ImGui::RenderTextClipped(pos, end, text, nullptr, nullptr, ImVec2(0, 1));
    if (!CanUse(address, 1, Perm_Rw))
        ImGui::RenderTextClipped(pos, end, "Read-only", nullptr, nullptr, ImVec2(1, 1));
    ImGui::PopStyleColor();
}

static void DrawValues()
{
    auto& g = g_Viewer;
    const u64 size = Types[g.Type].Size, start = g.Areas[g.AreaIndex].Start;
    const int columns = LineSize / size;
    const bool is_hex = g.Type == Type_Hex;
    const ImVec2 cell(is_hex ? ByteWidth : (Width - AddressWidth) / columns, LineHeight);
    const float text_y = (LineHeight - Theme::SmallTextSize) / 2;
    const ImVec2 first = ImGui::GetCursorPos();
    u64 followed = 0, leads_to = 0, focused = UINT64_MAX;
    bool is_empty = false;
    for (u64 i = 0; i < LineCount; i++)
    {
        const u64 address = g.Page + i * LineSize;
        ImGui::SetCursorPos(ImVec2(first.x, first.y + i * LineHeight)); // an open text field makes its line higher
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        char text[20];
        snprintf(text, sizeof(text), "%08lX", (unsigned long)(address - start));
        ImGui::GetWindowDrawList()->AddText(ImVec2(pos.x, pos.y + text_y), Theme::DimColor, text);
        const bool was_empty = std::exchange(is_empty, !CanUse(address, LineSize, Perm_R));
        if (is_empty)
        {
            if (!was_empty)
                ImGui::GetWindowDrawList()->AddText(ImVec2(pos.x + AddressWidth + CellPadding, pos.y + text_y), Theme::DimColor, "Nothing there");
            ImGui::Dummy(ImVec2(Width, LineHeight));
            continue;
        }
        u8 bytes[LineSize];
        memcpy(bytes, (const void*)address, LineSize);
        ImGui::SetCursorPosX(first.x + AddressWidth);
        for (int j = 0; j < columns; j++)
        {
            u64 value = 0;
            memcpy(&value, &bytes[j * size], size);
            if (j > 0)
                ImGui::SameLine(0, is_hex && j == columns / 2 ? Theme::Gap : 0);
            if (DrawValue(i * columns + j, address + j * size, value, cell))
            {
                followed = address + j * size;
                leads_to = value;
            }
            if (ImGui::IsItemFocused())
                focused = address + j * size;
        }
        if (is_hex)
            DrawLetters(ImVec2(pos.x + Width - LettersWidth + Theme::Gap, pos.y + text_y), bytes);
    }
    ImGui::SetCursorPos(ImVec2(first.x, first.y + LineCount * LineHeight));
    g.FocusTarget = false; // it can be where nothing is
    if (focused != UINT64_MAX)
        DrawStatus(focused);
    else
        ImGui::Dummy(ImVec2(Width, LineHeight));
    if (leads_to != 0)
    {
        g.Target = followed; // to come back to
        GoTo(leads_to);
        g.FocusTarget = true;
    }
}

static void DrawMemory()
{
    // imgui closes an open list before this, so a b that did that comes with the focus
    const bool is_focused = ImGui::IsWindowFocused() && ImGui::GetCurrentContext()->NavWindowingTarget == nullptr;
    const bool has_focus = std::exchange(g_Viewer.HadFocus, is_focused) && is_focused;
    DrawPlace(has_focus);
    DrawPageButtons(has_focus);
    ImGui::PushFont(nullptr, Theme::SmallTextSize);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableRounding, 4.0f);
    DrawValues();
    ImGui::PopStyleVar(2);
    ImGui::PopFont();
}

void MemoryViewer_Draw()
{
    auto& g = g_Viewer;
    g.Region = {};
    UpdateAreas();
    if (!g.IsOpened)
        MemoryViewer_GoTo((const void*)g.Areas[std::min((int)g.Areas.size() - 1, 2)].Start);
    ImGui::SetNextWindowContentSize(ImVec2(Width, 0));
    if (Theme::BeginWindow("Memory"))
        DrawMemory();
    Theme::EndWindow();
}
