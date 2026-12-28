#pragma once
#include "text.h"

namespace Theme
{
// like ImGui::BeginTable(), with the space that controls need. with ImGuiTableFlags_BordersInnerH it's for text:
// there are lines between the rows, and they are as high as those with controls. ends with EndTable(), but only if it's true
inline bool BeginTable(const char* id, int columns, ImGuiTableFlags flags = 0)
{
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(Gap / 2, flags & ImGuiTableFlags_BordersInnerH ? 10.0f : 4.0f));
    if (ImGui::BeginTable(id, columns, flags))
        return true;
    ImGui::PopStyleVar();
    return false;
}

inline void EndTable()
{
    ImGui::EndTable();
    ImGui::PopStyleVar();
}

// the names of the columns. imgui's own can be reached with a controller, but do nothing
inline void TableHeader()
{
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::TableHeadersRow();
    ImGui::PopItemFlag();
}
}
