#pragma once
#include "text.h"

namespace Theme
{
// ImGui::BeginTable() with enough space for controls. for text, add ImGuiTableFlags_BordersInnerH. it draws lines
// between the rows, and makes them as high as those with controls. only call EndTable() if this returned true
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

// the names of the columns, which a controller skips
inline void TableHeader()
{
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::TableHeadersRow();
    ImGui::PopItemFlag();
}
}
