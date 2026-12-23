// starts and stops kaihen plugins

#include "imgui.h"
#include "imgui_internal.h"
#include "link.h"
#include "manager.h"
#include "overlay.h"
#include <algorithm>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static constexpr char  OwnName[] = "nx2-imgui-plugins";
static constexpr float Width = 760, RowHeight = 60, MaxShownRows = 8.5f; // half of one shows that there are more
static constexpr float ControlHeight = 40, ButtonWidth = 104, Gap = 10, SmallText = 16;
// from the left
static constexpr float StopX = Width - ButtonWidth, RestartX = StopX - Gap - ButtonWidth, BootX = RestartX - 80, NameX = 28;

static constexpr ImU32 ErrorColor = IM_COL32(255, 130, 110, 255);
static constexpr ImU32 RunningColor = IM_COL32(110, 210, 130, 255);
static constexpr ImU32 BusyColor = IM_COL32(240, 190, 90, 255);
static constexpr ImU32 DimColor = IM_COL32(255, 255, 255, 150);
static constexpr ImU32 LineColor = IM_COL32(255, 255, 255, 25);
static constexpr ImU32 StartColor = IM_COL32(40, 100, 180, 255);
static constexpr ImU32 ButtonColor = IM_COL32(62, 66, 76, 255);

struct StateText
{
    ImU32 Color;
    char  Text[64];
};

static StateText GetErrorText(const char* what, Result rc)
{
    const char* why = nullptr;
    switch (rc)
    {
    case HenResult_NoFile:         why = "its .nso file is missing"; break;
    case HenResult_BadFile:        why = "its .nso file is broken"; break;
    case HenResult_Exited:         why = "it closed right away"; break;
    case HenResult_Busy:           why = "kaiHEN is busy"; break;
    case HenResult_UnknownProcess: why = "restart the console"; break;
    case HenResult_StillRunning:   why = "it needs longer"; break;
    }
    StateText state = { ErrorColor, {} };
    if (why != nullptr)
        snprintf(state.Text, sizeof(state.Text), "%s: %s", what, why);
    else
        snprintf(state.Text, sizeof(state.Text), "%s: error 0x%x", what, rc);
    return state;
}

static StateText GetStateText(const Manager& m, const ListedPlugin& plugin)
{
    static constexpr const char* doing[] = { "", "Starting...", "Stopping...", "Restarting...", "Stopping..." };
    static constexpr const char* cant[] = { "", "Can't start", "Can't stop", "Can't restart", "Can't stop" };
    const bool is_last = strcmp(m.ActionName.name, plugin.Name.name) == 0;
    StateText state = { BusyColor, {} };
    if (is_last && m.IsBusy)
        strcpy(state.Text, doing[m.Action]);
    else if (is_last && R_FAILED(m.ActionError))
        return GetErrorText(cant[m.Action], m.ActionError);
    else if (plugin.State == HenState_Running)
        state = { RunningColor, "Running" };
    else if (plugin.State == HenState_Closing)
        strcpy(state.Text, "Closing...");
    else if (plugin.State == HenState_Unknown)
        strcpy(state.Text, "Unknown, restart the console");
    else if (plugin.StartsAtBoot && !plugin.WasRunning && R_FAILED(plugin.BootError))
        return GetErrorText("Failed at boot", plugin.BootError);
    else
        state = { DimColor, "Off" };
    return state;
}

static bool Button(const char* label, ImU32 color)
{
    ImGui::PushStyleColor(ImGuiCol_Button, color);
    const bool pressed = ImGui::Button(label, ImVec2(ButtonWidth, ControlHeight));
    ImGui::PopStyleColor();
    return pressed;
}

static void DrawButtons(const Manager& m, const ListedPlugin& plugin, ImVec2 pos)
{
    ImGui::BeginDisabled(m.IsBusy || plugin.State == HenState_Unknown);
    if (plugin.State == HenState_Running)
    {
        ImGui::SetCursorPos(ImVec2(pos.x + RestartX, pos.y));
        if (Button("Restart", ButtonColor))
            Manager_Run(plugin.Name, HenActionType_Restart);
    }
    ImGui::SetCursorPos(ImVec2(pos.x + StopX, pos.y));
    // one that was asked to close already is ended without waiting for it
    if (plugin.State == HenState_Stopped ? Button("Start###run", StartColor) : Button(plugin.State == HenState_Closing ? "End now###run" : "Stop###run", ButtonColor))
        Manager_Run(plugin.Name, plugin.State == HenState_Stopped ? HenActionType_Start : plugin.State == HenState_Closing ? HenActionType_ForceStop : HenActionType_Stop);
    ImGui::EndDisabled();
}

static void DrawPlugin(const Manager& m, ListedPlugin& plugin)
{
    ImGui::PushID(plugin.Name.name);
    const ImVec2 start = ImGui::GetCursorPos(), screen = ImGui::GetCursorScreenPos();
    const StateText state = GetStateText(m, plugin);
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddCircleFilled(ImVec2(screen.x + 9, screen.y + RowHeight / 2), 6, state.Color);
    const ImVec2 name(screen.x + NameX, screen.y + 9), name_end(screen.x + BootX - Gap, screen.y + RowHeight);
    ImGui::RenderTextEllipsis(list, name, name_end, name_end.x, plugin.Name.name, nullptr, nullptr);
    list->AddText(nullptr, SmallText, ImVec2(name.x, screen.y + 33), state.Color, state.Text);
    list->AddLine(screen, ImVec2(screen.x + Width, screen.y), LineColor);

    // the list can be dragged by the names. imgui itself only has the scrollbar
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::InvisibleButton("drag", ImVec2(BootX - Gap, RowHeight));
    ImGui::PopItemFlag();
    if (ImGui::IsItemActive())
        ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetIO().MouseDelta.y);

    const ImVec2 controls(start.x, start.y + (RowHeight - ControlHeight) / 2);
    ImGui::SetCursorPos(ImVec2(controls.x + BootX, controls.y));
    bool starts = plugin.StartsAtBoot;
    if (ImGui::Checkbox("##boot", &starts))
        Manager_SetStartsAtBoot(plugin, starts);
    DrawButtons(m, plugin, controls);
    ImGui::SetCursorPos(ImVec2(start.x, start.y + RowHeight));
    ImGui::Dummy(ImVec2(0, 0));
    ImGui::PopID();
}

// all plugins share it
static void DrawFreeMemory()
{
    u64 total, used;
    if (R_FAILED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) || R_FAILED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)))
        return;
    ImGui::Text("%d MB of memory free", (int)((total - used) >> 20));
}

static void DrawList(Manager& m)
{
    // without these two there is no menu to start them again
    const auto shows_menu = [](const ListedPlugin& plugin) { return plugin.IsSelf || strcasecmp(plugin.Name.name, LinkPluginName) == 0; };
    const int rows = m.Count - (int)std::count_if(m.Plugins, m.Plugins + m.Count, shows_menu);
    if (rows == 0)
    {
        ImGui::Text("There are no other plugins in /kaihen/plugins.");
        return;
    }

    const float start = ImGui::GetCursorPosX(), boot = BootX + (ControlHeight - ImGui::CalcTextSize("At boot").x) / 2;
    ImGui::PushStyleColor(ImGuiCol_Text, DimColor);
    DrawFreeMemory();
    ImGui::SameLine(start + boot);
    ImGui::Text("At boot");
    ImGui::PopStyleColor();

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    const float scrollbar = rows > MaxShownRows ? Gap + ImGui::GetStyle().ScrollbarSize : 0;
    ImGui::BeginChild("list", ImVec2(Width + scrollbar, std::min((float)rows, MaxShownRows) * RowHeight), ImGuiChildFlags_NavFlattened);
    for (int i = 0; i < m.Count; i++)
        if (!shows_menu(m.Plugins[i]))
            DrawPlugin(m, m.Plugins[i]);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    if (m.HasMore)
        ImGui::TextDisabled("There are more plugins than fit in this list");
}

static void DrawMenu()
{
    Manager& m = Manager_Update();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 12));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 10));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 12.0f);
    ImGui::SetNextWindowPos(ImVec2(640, 360), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::Begin("Plugins", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse))
    {
        if (!m.CanRead)
            ImGui::Text("Can't read /kaihen/plugins.");
        else if (m.Error == HenResult_UnknownCommand)
            ImGui::Text("This kaiHEN is too old, update it first.");
        else if (R_FAILED(m.Error))
            ImGui::Text("Can't reach kaiHEN: error 0x%x", m.Error);
        else
            DrawList(m);
        if (m.CantSave)
            ImGui::TextColored(ImColor(ErrorColor), "Can't save that, see /logs/%s.log", OwnName);
    }
    ImGui::End();
    ImGui::PopStyleVar(5);
}

int main()
{
    OverlayInfo info = {};
    info.Name = OwnName;
    info.DrawMenu = DrawMenu;
    return Overlay_Run(info);
}
