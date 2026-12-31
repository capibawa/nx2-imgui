// starts and stops kaihen plugins

#include "bundled.h"
#include "link.h"
#include "manager.h"
#include <algorithm>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static constexpr char  OwnName[] = "nx2-imgui-plugins";
static constexpr float Width = 760, ButtonWidth = 104, BootWidth = 80, ShownRows = 8.5f; // half of one shows that there are more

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
    case HenResult_NoFile:         why = "missing .nso file"; break;
    case HenResult_BadFile:        why = "invalid .nso file"; break;
    case HenResult_Exited:         why = "plugin exited immediately"; break;
    case HenResult_Busy:           why = "kaiHEN is busy"; break;
    case HenResult_UnknownProcess: why = "restart the console"; break;
    case HenResult_StillRunning:   why = "plugin still running"; break;
    }
    StateText state = { Theme::ErrorColor, {} };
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
    StateText state = { Theme::BusyColor, {} };
    if (is_last && m.IsBusy)
        strcpy(state.Text, doing[m.Action]);
    else if (is_last && R_FAILED(m.ActionError))
        return GetErrorText(cant[m.Action], m.ActionError);
    else if (!plugin.IsKnown)
        strcpy(state.Text, "Checking...");
    else if (plugin.State == HenState_Running)
        state = { Theme::GoodColor, "Running" };
    else if (plugin.State == HenState_Closing)
        strcpy(state.Text, "Closing...");
    else if (plugin.State == HenState_Unknown)
        state = { Theme::ErrorColor, "Unknown state. Restart the console." };
    else if (plugin.StartsAtBoot && !plugin.WasRunning && R_FAILED(plugin.BootError))
        return GetErrorText("Failed at boot", plugin.BootError);
    else
        state = { Theme::DimColor, "Off" };
    return state;
}

static void DrawButtons(const Manager& m, const ListedPlugin& plugin)
{
    if (!plugin.IsKnown)
        return Theme::KeepFocus();
    static constexpr ImVec2 size(ButtonWidth, 0);
    ImGui::BeginDisabled(plugin.State == HenState_Unknown);
    // only looks disabled, or a controller would move to the switches meanwhile
    const bool dim = m.IsBusy && plugin.State != HenState_Unknown;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (dim ? ImGui::GetStyle().DisabledAlpha : 1));
    const bool had_restart = ImGui::GetCurrentContext()->NavId == ImGui::GetID("Restart");
    const auto run = [&](HenActionType action) { if (!m.IsBusy) Manager_Run(plugin.Name, action); };
    // a finger that is still on the button didn't choose what it says now
    int* last_state = ImGui::GetStateStorage()->GetIntRef(ImGui::GetID("state"), plugin.State);
    if (*last_state != (int)plugin.State && ImGui::GetActiveID() == ImGui::GetID("###run"))
        ImGui::ClearActiveID();
    *last_state = plugin.State;
    if (plugin.State == HenState_Running)
    {
        if (Theme::Button("Restart", size))
            run(HenActionType_Restart);
        ImGui::SameLine();
    }
    if (plugin.State == HenState_Stopped)
    {
        if (Theme::Button("Start###run", size))
            run(HenActionType_Start);
    }
    // one that was asked to close already is ended without waiting for it
    else if (plugin.State == HenState_Closing)
    {
        if (Theme::DangerButton("End now###run", size))
            run(HenActionType_ForceStop);
    }
    else if (Theme::Button("Stop###run", size))
        run(HenActionType_Stop);
    if (had_restart && plugin.State != HenState_Running)
        ImGui::FocusItem();
    ImGui::PopStyleVar();
    ImGui::EndDisabled();
}

static void DrawPlugin(const Manager& m, ListedPlugin& plugin)
{
    const StateText state = GetStateText(m, plugin);
    // only a running one has two buttons
    const float buttons = (plugin.State == HenState_Running ? 2 : 1) * (ButtonWidth + Theme::Gap);
    Theme::Row({ .Name = plugin.Name.name, .Text = state.Text, .Color = state.Color, .HasDot = true }, buttons + BootWidth, [&]
    {
        // comes first, so that a controller doesn't start at a button that stops something
        const ImVec2 pos = ImGui::GetCursorPos();
        ImGui::SetCursorPosX(pos.x + buttons);
        if (Theme::Switch("##boot", plugin.StartsAtBoot, BootWidth))
            Manager_SetStartsAtBoot(plugin, !plugin.StartsAtBoot);
        ImGui::SetCursorPos(pos);
        DrawButtons(m, plugin);
    });
}

// all plugins share it
static void DrawFreeMemory()
{
    u64 total, used;
    if (R_FAILED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) || R_FAILED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)))
        return ImGui::TextUnformatted("Free memory unavailable");
    ImGui::Text("%d MB free", (int)((total - used) >> 20));
}

static void DrawList(Manager& m)
{
    const auto is_hidden = [](const ListedPlugin& plugin)
    {
        // without these two there is no menu to start them again
        const bool shows_menu = plugin.IsSelf || strcasecmp(plugin.Name.name, OwnName) == 0 || strcasecmp(plugin.Name.name, LinkPluginName) == 0;
        return shows_menu || (plugin.IsRemoved && plugin.State == HenState_Stopped);
    };
    const int rows = m.Count - (int)std::count_if(m.Plugins, m.Plugins + m.Count, is_hidden);
    if (rows == 0)
        return Theme::Message("No other plugins", Width, "Copy plugin .nso files to /kaihen/plugins");

    const float start = ImGui::GetCursorPosX(), boot = Width - (BootWidth + ImGui::CalcTextSize("At boot").x) / 2;
    ImGui::PushStyleColor(ImGuiCol_Text, Theme::DimColor);
    DrawFreeMemory();
    ImGui::SameLine(start + boot);
    ImGui::Text("At boot");
    ImGui::PopStyleColor();

    Theme::BeginList("list", Width, rows, ShownRows - (m.HasMore && m.CantSave ? 1 : 0)); // or both messages wouldn't fit
    for (int i = 0; i < m.Count; i++)
        if (!is_hidden(m.Plugins[i]))
            DrawPlugin(m, m.Plugins[i]);
    Theme::EndList();
    if (m.HasMore)
    {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Theme::Gap);
        Theme::SmallHint("Plugin limit reached. Some entries are hidden.", Width);
    }
}

static void DrawMenu()
{
    Manager& m = Manager_Update();
    if (Bundled::BeginListWindow("Plugin Manager", Width))
    {
        Theme::AlignFirstText();
        if (!m.CanRead)
            Theme::Message("Can't read the plugins", Width, "Check /kaihen/plugins on the SD card", Theme::ErrorColor);
        else if (m.Error == HenResult_UnknownCommand)
            Theme::Message("Update kaiHEN", Width, "This version can't start or stop plugins from the menu.", Theme::ErrorColor);
        else if (R_FAILED(m.Error))
        {
            char text[32];
            snprintf(text, sizeof(text), "Error 0x%x", m.Error);
            Theme::Message("Can't reach kaiHEN", Width, text, Theme::ErrorColor);
        }
        else
            DrawList(m);
        if (m.CantSave)
        {
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (Theme::RowHeight - Theme::ControlHeight) / 2);
            Theme::Footer([] { Theme::FooterHint("Can't save startup settings. See /logs/nx2-imgui-plugins.log", Width, Theme::ErrorColor); });
        }
    }
    Bundled::EndWindow();
}

int main()
{
    OverlayInfo info = Bundled::Info(OwnName, "Plugin Manager", DrawMenu);
    info.OnOpenMenu = Manager_Open;
    return Overlay_Run(info);
}
