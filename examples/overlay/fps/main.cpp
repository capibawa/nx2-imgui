// shows the frame rate and cpu load of the game

#include "game_stats.h"
#include "overlay.h"
#include "settings.h"
#include "theme.h"
#include <algorithm>
#include <stdio.h>
#include <string.h>

static constexpr u32   IntervalMs = 500, SaveDelayMs = 500;
static constexpr int   HistoryCount = 60; // 30 seconds
static constexpr float Margin = 8.0f, MenuWidth = 480, ControlWidth = 200;
static constexpr float TextSizes[] = { 16.0f, 20.0f, 26.0f };
// times the text size
static constexpr float FpsSize = 1.6f, FpsGap = 0.3f, CpuLabelWidth = 1.9f, CpuBoxWidth = 1.45f;

static constexpr ImU32 EmptyColor = IM_COL32(255, 255, 255, 30);
static constexpr ImU32 GraphColor = IM_COL32(90, 200, 250, 255);
static constexpr ImU32 GraphFillColor = IM_COL32(90, 200, 250, 80);

static Settings  g_Settings, g_Saved;
static bool      g_CanSave;
static GameStats g_Stats;
static u32       g_History[HistoryCount]; // oldest first
static int       g_HistoryCount;

static u64 NowMs() { return armTicksToNs(armGetSystemTick()) / 1000000; }

static void LoadSettings()
{
    static bool loaded;
    if (loaded)
        return;
    loaded = true;
    char text[1024];
    g_CanSave = Overlay_LoadSettings(text, sizeof(text));
    g_Settings = g_Saved = Settings_Parse(text);
    Overlay_SetHudShown(g_Settings.Shown);
}

static void SaveSettings()
{
    static Settings last;
    static u64 changed_at;
    const u64 now = NowMs();
    if (!(g_Settings == last))
        changed_at = now;
    last = g_Settings;
    // not while a slider moves. with a controller it can stay active until the menu closes
    if (!g_CanSave || g_Settings == g_Saved || (ImGui::IsAnyItemActive() && now < changed_at + SaveDelayMs))
        return;
    char text[1024];
    Settings_Format(g_Settings, text, sizeof(text));
    g_CanSave = Overlay_SaveSettings(text);
    g_Saved = g_Settings;
}

static void UpdateStats()
{
    static u64 known_pid, read_at;
    const u64 pid = Overlay_GetStatus().GamePid;
    const u64 now = NowMs();
    // while the menu is open, the hud is drawn at 60 hz
    if (pid == known_pid && now < read_at)
        return;
    // a new game, or the hud was off
    if (pid != known_pid || now > read_at + 4 * IntervalMs)
        g_HistoryCount = 0;
    known_pid = pid;
    read_at = now + IntervalMs * 9 / 10;

    g_Stats = GameStats_Read(pid);
    if (g_Stats.State != GameStatsState_Ok)
        return;
    if (g_HistoryCount == HistoryCount)
        memmove(g_History, g_History + 1, --g_HistoryCount * sizeof(g_History[0]));
    g_History[g_HistoryCount++] = g_Stats.Fps;
}

static void TextRight(float right, float y, const char* text)
{
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::SetCursorPos(ImVec2(right - ImGui::CalcTextSize(text).x, y));
    ImGui::TextUnformatted(text);
}

static float GetFpsWidth(float size)
{
    char text[16];
    snprintf(text, sizeof(text), "%u", g_Stats.Fps);
    ImGui::PushFont(nullptr, size * FpsSize);
    float width = ImGui::CalcTextSize(text).x;
    ImGui::PopFont();
    ImGui::PushFont(nullptr, size);
    width += size * FpsGap + ImGui::CalcTextSize("FPS").x;
    ImGui::PopFont();
    return width;
}

static void DrawFps(float size, float width)
{
    const float left = ImGui::GetCursorPosX(), top = ImGui::GetCursorPosY(), big = size * FpsSize;
    const float baseline = top + (big - size) * 0.8f;
    ImGui::PushFont(nullptr, big);
    ImGui::Text("%u", g_Stats.Fps);
    ImGui::PopFont();
    ImGui::PushStyleColor(ImGuiCol_Text, DimColor);
    ImGui::SameLine(0.0f, size * FpsGap);
    ImGui::SetCursorPosY(baseline);
    ImGui::Text("FPS");
    if (g_Settings.FrameTime)
    {
        char text[16];
        snprintf(text, sizeof(text), "%.1f ms", g_Stats.FrameMs);
        TextRight(left + width, baseline, text);
    }
    ImGui::PopStyleColor();
    ImGui::SetCursorPosY(top + big);
    ImGui::Dummy(ImVec2(width, 0.0f));
}

static void DrawGraph(float size, float width)
{
    u32 low = ~0u, high = 0, sum = 0;
    for (int i = 0; i < g_HistoryCount; i++)
    {
        low = std::min(low, g_History[i]);
        high = std::max(high, g_History[i]);
        sum += g_History[i];
    }

    // the frame rate can be a bit over 60
    const float top = high > 65 ? 120.0f : 60.0f, height = size * 2.0f, step = width / HistoryCount;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float bottom = pos.y + height;
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(pos, ImVec2(pos.x + width, bottom), EmptyColor);
    for (int i = 0; i < g_HistoryCount; i++)
    {
        const float x = pos.x + width - (g_HistoryCount - i) * step;
        const float y = bottom - std::min(g_History[i] / top, 1.0f) * (height - 2.0f);
        list->AddRectFilled(ImVec2(x, y), ImVec2(x + step, bottom), GraphFillColor);
        list->AddRectFilled(ImVec2(x, y - 2.0f), ImVec2(x + step, y), GraphColor);
    }
    ImGui::Dummy(ImVec2(width, height));

    ImGui::PushFont(nullptr, size * 0.8f);
    ImGui::PushStyleColor(ImGuiCol_Text, DimColor);
    const ImVec2 start = ImGui::GetCursorPos();
    char text[16];
    ImGui::Text("Low %u", low);
    snprintf(text, sizeof(text), "Avg %u", (sum + g_HistoryCount / 2) / g_HistoryCount);
    TextRight(start.x + width, start.y, text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// a box for each core that fills up
static void DrawCpuLoad(float size, float width)
{
    const float gap = 3.0f, height = size * 1.1f, label = size * CpuLabelWidth;
    const float step = (width - label + gap) / g_Stats.CoreCount;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImGui::PushFont(nullptr, size * 0.8f);
    const float text_y = pos.y + (height - ImGui::GetFontSize()) / 2;
    list->AddText(ImVec2(pos.x, text_y), DimColor, "CPU");
    for (int i = 0; i < g_Stats.CoreCount; i++)
    {
        const int load = g_Stats.CoreLoad[i];
        const ImU32 color = load >= 90 ? IM_COL32(210, 60, 60, 255) : load >= 70 ? IM_COL32(190, 130, 30, 255) : IM_COL32(50, 140, 80, 255);
        const ImVec2 start(pos.x + label + i * step, pos.y), end(start.x + step - gap, pos.y + height);
        list->AddRectFilled(start, end, EmptyColor);
        list->AddRectFilled(ImVec2(start.x, end.y - height * load / 100), end, color);
        char text[8];
        snprintf(text, sizeof(text), "%d", load);
        list->AddText(ImVec2((start.x + end.x - ImGui::CalcTextSize(text).x) / 2, text_y), IM_COL32_WHITE, text);
    }
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(width, height));
}

static void DrawHud()
{
    LoadSettings();
    SaveSettings();
    if (!g_Settings.Shown)
        return;
    UpdateStats();

    const float size = TextSizes[g_Settings.TextSize];
    const bool right = g_Settings.Corner & 1, bottom = g_Settings.Corner & 2;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(right ? screen.x - Margin : Margin, bottom ? screen.y - Margin : Margin), ImGuiCond_Always, ImVec2(right, bottom));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(12, 14, 20, g_Settings.Background * 255 / 100));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, size * 0.4f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(size * 0.5f, size * 0.3f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(size * 0.3f, size * 0.2f));
    const bool cpu = g_Settings.CpuLoad && g_Stats.CoreCount > 0;
    float width = 0.0f;
    if (g_Stats.State == GameStatsState_Ok)
    {
        width = g_Settings.FrameTime || g_Settings.Graph ? size * 10.0f : GetFpsWidth(size);
        if (cpu)
            width = std::max(width, size * (CpuLabelWidth + CpuBoxWidth * g_Stats.CoreCount));
    }
    // imgui would only resize it in the next frame, half a second later
    ImGui::SetNextWindowContentSize(ImVec2(width, 0.0f));
    ImGui::Begin("fps", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PushFont(nullptr, size);
    switch (g_Stats.State)
    {
    case GameStatsState_Ok:
        DrawFps(size, width);
        if (g_Settings.Graph)
            DrawGraph(size, width);
        if (cpu)
            DrawCpuLoad(size, width);
        break;
    case GameStatsState_NoAccess: ImGui::Text("No FPS: kaiHEN's attach module isn't in this game"); break;
    case GameStatsState_NoData:   ImGui::Text("No FPS: this kaiHEN doesn't count frames"); break;
    case GameStatsState_NoFrames: ImGui::Text("Waiting for the game"); break;
    }
    ImGui::PopFont();
    ImGui::End();
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor();
}

// a row with the name on the left and space for its control on the right. true if the name was tapped
static bool BeginSetting(const char* name, float control_width)
{
    const ImVec2 start = ImGui::GetCursorPos();
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    const bool tapped = ImGui::InvisibleButton(name, ImVec2(MenuWidth - control_width, ControlHeight));
    ImGui::PopItemFlag();
    ImGui::SetCursorPos(start);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(name);
    ImGui::SameLine(start.x + MenuWidth - control_width);
    ImGui::SetNextItemWidth(control_width);
    return tapped;
}

static void DrawSwitch(const char* name, const char* id, int* value)
{
    if (BeginSetting(name, ControlHeight))
        *value = !*value;
    ImGui::CheckboxFlags(id, value, 1);
    ImGui::Separator();
}

static void DrawSettings(Settings& s)
{
    DrawSwitch("Show FPS", "##shown", &s.Shown);
    ImGui::BeginDisabled(!s.Shown);
    DrawSwitch("Frame time", "##time", &s.FrameTime);
    DrawSwitch("Graph of the last 30 seconds", "##graph", &s.Graph);
    DrawSwitch("CPU load of each core", "##cpu", &s.CpuLoad);
    BeginSetting("Corner", ControlWidth);
    ImGui::Combo("##corner", &s.Corner, "Top left\0Top right\0Bottom left\0Bottom right\0");
    ImGui::Separator();
    BeginSetting("Size", ControlWidth);
    ImGui::Combo("##size", &s.TextSize, "Small\0Medium\0Large\0");
    ImGui::Separator();
    BeginSetting("Background", ControlWidth);
    ImGui::SliderInt("##background", &s.Background, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp);
    ImGui::Separator();
    ImGui::EndDisabled();
    if (ImGui::Button("Reset", ImVec2(MenuWidth, ControlHeight)))
        s = Settings();
}

static void DrawMenu()
{
    LoadSettings();
    PushTheme();
    // not in a corner, those are for the hud
    ImGui::SetNextWindowPos(ImVec2(640, 360), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowContentSize(ImVec2(MenuWidth, 0));
    if (ImGui::Begin("FPS overlay", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse))
    {
        DrawSettings(g_Settings);
        Overlay_SetHudShown(g_Settings.Shown);
        SaveSettings();
        if (!g_CanSave)
            ImGui::TextColored(ImColor(ErrorColor), "Can't save that, see /logs/nx2-imgui-fps.log");
        if (Overlay_GetStatus().GamePid == 0)
            SmallHint("Shows up when a game is running");
    }
    ImGui::End();
    PopTheme();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-fps";
    info.DrawMenu = DrawMenu;
    info.DrawHud = DrawHud;
    info.HudIntervalMs = IntervalMs;
    return Overlay_Run(info);
}
