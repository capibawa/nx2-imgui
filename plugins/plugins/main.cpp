// starts and stops kaihen plugins

#include "link.h"
#include "manager.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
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
    case HenResult_NoFile:         why = "its .nso file is missing"; break;
    case HenResult_BadFile:        why = "its .nso file is broken"; break;
    case HenResult_Exited:         why = "it closed right away"; break;
    case HenResult_Busy:           why = "kaiHEN is busy"; break;
    case HenResult_UnknownProcess: why = "restart the console instead"; break;
    case HenResult_StillRunning:   why = "it needs longer"; break;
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
        state = { Theme::DimColor, "Checking..." };
    else if (plugin.State == HenState_Running)
        state = { Theme::GoodColor, "Running" };
    else if (plugin.State == HenState_Closing)
        strcpy(state.Text, "Closing...");
    else if (plugin.State == HenState_Unknown)
        strcpy(state.Text, "Unknown, restart the console");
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
    // only looks disabled, or a controller would go to the checkboxes meanwhile
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (m.IsBusy ? ImGui::GetStyle().DisabledAlpha : 1));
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
        return;
    ImGui::Text("%d MB of memory free", (int)((total - used) >> 20));
}

static void DrawList(Manager& m)
{
    // without these two there is no menu to start them again
    const auto shows_menu = [](const ListedPlugin& plugin) { return plugin.IsSelf || strcasecmp(plugin.Name.name, OwnName) == 0 || strcasecmp(plugin.Name.name, LinkPluginName) == 0; };
    const int rows = m.Count - (int)std::count_if(m.Plugins, m.Plugins + m.Count, shows_menu);
    if (rows == 0)
        return Theme::Header({ .Name = "No other plugins", .Text = "Copy their folders to /kaihen/plugins", .HasDot = true }, Width);

    Theme::AlignFirstText();
    const float start = ImGui::GetCursorPosX(), boot = Width - (BootWidth + ImGui::CalcTextSize("At boot").x) / 2;
    ImGui::PushStyleColor(ImGuiCol_Text, Theme::DimColor);
    DrawFreeMemory();
    ImGui::SameLine(start + boot);
    ImGui::Text("At boot");
    ImGui::PopStyleColor();

    Theme::BeginList("list", Width, rows, ShownRows);
    for (int i = 0; i < m.Count; i++)
        if (!shows_menu(m.Plugins[i]))
            DrawPlugin(m, m.Plugins[i]);
    Theme::EndList();
    if (m.HasMore)
    {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Theme::Gap);
        ImGui::TextDisabled("There are more plugins than fit in this list");
    }
}

// instead of the list
static void DrawProblem(const char* name, const char* text)
{
    Theme::Header({ .Name = name, .Text = text, .Color = Theme::ErrorColor, .HasDot = true }, Width);
}

static void DrawMenu()
{
    Manager& m = Manager_Update();
    ImGui::SetNextWindowPos(ImVec2(640, 360), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    // as wide as its rows or text, but even
    ImGui::SetNextWindowSizeConstraints(ImVec2(Width + 2 * Theme::WindowPadding, 0), ImVec2(FLT_MAX, FLT_MAX), [](ImGuiSizeCallbackData* data) { data->DesiredSize.x = ImCeil(data->DesiredSize.x / 2) * 2; });
    if (Theme::BeginWindow("Plugins", nullptr, ImGuiWindowFlags_NoMove))
    {
        if (!m.CanRead)
            DrawProblem("Can't read the plugins", "Check /kaihen/plugins on the SD card");
        else if (m.Error == HenResult_UnknownCommand)
            DrawProblem("This kaiHEN is too old", "Update it to start and stop plugins here");
        else if (R_FAILED(m.Error))
        {
            char text[32];
            snprintf(text, sizeof(text), "Error 0x%x", m.Error);
            DrawProblem("Can't reach kaiHEN", text);
        }
        else
            DrawList(m);
        if (m.CantSave)
        {
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Theme::Gap);
            Theme::TextColored(Theme::ErrorColor, "Can't save that, see /logs/%s.log", OwnName);
        }
    }
    Theme::EndWindow();
}

int main()
{
    OverlayInfo info = {};
    info.Name = OwnName;
    info.Title = "Plugins";
    info.Version = APP_VERSION;
    info.Author = "capibawa";
    info.Repository = "github.com/capibawa/nx2-imgui";
    info.OnDrawMenu = DrawMenu;
    info.OnOpenMenu = Manager_Open;
    return Overlay_Run(info);
}
