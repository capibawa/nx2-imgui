// shows and changes values in the game's memory

#include "imgui.h"
#include "nx2-imgui/hooks.h"
#include "nx2-imgui/overlay.h"
#include "../../../src/common/setting_rows.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr struct { const char* Name; ImGuiDataType Type; u64 Size; } Types[] =
{
    { "1 byte", ImGuiDataType_U8, 1 }, { "2 bytes", ImGuiDataType_U16, 2 }, { "4 bytes", ImGuiDataType_S32, 4 }, { "Float", ImGuiDataType_Float, 4 },
};

struct Value { char Offsets[64]; int Type = 2; };
static Value g_Values[6];

// the game stops at an address that isn't mapped, so ask first
static bool CanUse(u64 address, u64 size, u32 permission)
{
    MemoryInfo region;
    u32 page;
    return address % size == 0 && R_SUCCEEDED(svcQueryMemory(&region, &page, address)) && (region.perm & permission) == permission &&
           address + size <= region.addr + region.size;
}

// "1234" is at main + 0x1234. with "1234 50", there is a pointer at main + 0x1234, and the value is 0x50 behind where it points to
static u64 FindValue(u64 address, const char* offsets)
{
    while (true)
    {
        char* end;
        address += strtoull(offsets, &end, 16);
        while (*end == ' ')
            end++;
        if (*end == 0)
            return address;
        if (end == offsets || !CanUse(address, sizeof(u64), Perm_R))
            return 0;
        address = *(const u64*)address;
        offsets = end;
    }
}

static void DrawValue(u64 start, Value& value)
{
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool is_first = &value == g_Values;
    ImGui::InputTextWithHint("##Offsets from main", is_first ? "Like 1234 or 1234 50" : "", value.Offsets, sizeof(value.Offsets));
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
    SettingRows::CompactChoice("##type", &value.Type, IM_ARRAYSIZE(Types), [](int i) { return Types[i].Name; });

    ImGui::TableNextColumn();
    if (value.Offsets[0] == 0)
        return;
    const auto& type = Types[value.Type];
    const u64 address = FindValue(start, value.Offsets);
    if (!CanUse(address, type.Size, Perm_R))
        return ImGui::TextDisabled("Nothing there");
    // imgui writes the text back when the field closes, so it needs all digits
    const bool is_float = type.Type == ImGuiDataType_Float;
    const char* format = is_float ? "%.9g" : nullptr;
    const ImGuiInputTextFlags flags = is_float ? ImGuiInputTextFlags_CharsScientific : ImGuiInputTextFlags_CharsDecimal;
    const bool can_change = CanUse(address, type.Size, Perm_Rw);
    u32 copy = 0;
    memcpy(&copy, (const void*)address, type.Size);
    ImGui::BeginDisabled(!can_change);
    ImGui::SetNextItemWidth(-FLT_MIN);
    // it also closes, and imgui writes, if a pointer led to constants in the meantime. the game would stop at that
    if (ImGui::InputScalar("##Value", type.Type, &copy, nullptr, nullptr, format, flags) && can_change)
        memcpy((void*)address, &copy, type.Size);
    ImGui::EndDisabled();
}

static void DrawMenu()
{
    static const u64 start = Code_GetMain().addr;
    ImGui::SetNextWindowPos(ImVec2(40, 40), ImGuiCond_Once);
    PushTheme();
    BeginWindow("Live Values");
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(Gap / 2, 4));
    if (ImGui::BeginTable("values", 3))
    {
        ImGui::TableSetupColumn("Offsets from main", ImGuiTableColumnFlags_WidthFixed, 260);
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 140);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 200);
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        ImGui::TableHeadersRow();
        ImGui::PopItemFlag();
        for (Value& value : g_Values)
        {
            ImGui::PushID(&value);
            DrawValue(start, value);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
    char text[64];
    snprintf(text, sizeof(text), "main is at %lX", start);
    SmallHint(text);
    ImGui::End();
    PopTheme();
}

int main() { return Overlay_Run({ .OnDrawMenu = DrawMenu }); }
