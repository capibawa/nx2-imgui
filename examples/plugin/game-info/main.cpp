// shows what game.h can find out about the running game, and reads a value from its memory

#include "imgui.h"
#include "nx2-imgui/game.h"
#include "nx2-imgui/overlay.h"
#include <stdio.h>
#include <string>

static struct
{
    u64                     Pid, TitleId;
    Result                  Error;
    std::vector<GameModule> Modules;
    std::string             BuildId;
} g_Info;

static Result ReadTitleId(u64 pid, u64* out)
{
    Result rc = pmdmntInitialize();
    if (R_FAILED(rc))
        return rc;
    rc = pmdmntGetProgramId(out, pid);
    pmdmntExit();
    return rc;
}

static void ReadInfo(u64 pid)
{
    g_Info = { .Pid = pid };
    if (pid == 0)
        return;
    g_Info.Error = ReadTitleId(pid, &g_Info.TitleId);
    Game game;
    if (R_SUCCEEDED(g_Info.Error))
        g_Info.Error = game.Open(pid);
    if (R_FAILED(g_Info.Error))
        return;
    g_Info.Modules = game.FindModules();
    if (g_Info.Modules.size() > 1)
        for (const u8 byte : game.ReadBuildId(g_Info.Modules[1]))
        {
            char hex[3];
            snprintf(hex, sizeof(hex), "%02X", byte);
            g_Info.BuildId += hex;
        }
    game.Close();
    game.Disconnect();
}

static const char* GetModuleName(size_t index)
{
    // homebrew only has one
    if (g_Info.Modules.size() == 1)
        return "main";
    return index == 0 ? "rtld" : index == 1 ? "main" : index == g_Info.Modules.size() - 1 ? "sdk" : "subsdk";
}

static void DrawModules()
{
    ImGui::SeparatorText("Modules");
    if (!ImGui::BeginTable("modules", 3, ImGuiTableFlags_SizingStretchSame))
        return;
    ImGui::TableSetupColumn("Name");
    ImGui::TableSetupColumn("Address");
    ImGui::TableSetupColumn("Size");
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::TableHeadersRow();
    ImGui::PopItemFlag();
    for (size_t i = 0; i < g_Info.Modules.size(); i++)
    {
        const GameModule& module = g_Info.Modules[i];
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(GetModuleName(i));
        ImGui::TableNextColumn();
        ImGui::Text("%lx", module.Start);
        ImGui::TableNextColumn();
        ImGui::Text("%.1f MB", (module.End - module.Start) / 1e6);
    }
    ImGui::EndTable();
}

static void DrawValue()
{
    ImGui::SeparatorText("Memory");
    static u64 offset;
    ImGui::InputScalar("Offset from main", ImGuiDataType_U64, &offset, nullptr, nullptr, "%lx", ImGuiInputTextFlags_CharsHexadecimal);
    // not open for longer than needed. the console can freeze when the game is closed, and other plugins need the connection
    Game game;
    if (R_FAILED(game.Open(g_Info.Pid)))
        return ImGui::TextDisabled("Can't reach the game");
    u32 value;
    const bool is_read = game.Read(g_Info.Modules[1].Start + offset, &value, sizeof(value));
    game.Close();
    game.Disconnect();
    if (is_read)
        ImGui::Text("%u (0x%08x)", value, value);
    else
        ImGui::TextDisabled("There is nothing to read");
}

static void DrawMenu()
{
    // an error can be gone the next time, other programs use the same services
    if (const u64 pid = Overlay_GetStatus().GamePid; pid != g_Info.Pid || R_FAILED(g_Info.Error))
        ReadInfo(pid);
    ImGui::Begin("Game info", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    if (g_Info.Pid == 0)
        ImGui::Text("No game is running");
    else if (R_FAILED(g_Info.Error))
        ImGui::Text("Can't read the game: 0x%x", g_Info.Error);
    else
    {
        ImGui::Text("Title ID  %016lx", g_Info.TitleId);
        ImGui::Text("Build ID  %s", g_Info.BuildId.empty() ? "not found" : g_Info.BuildId.c_str());
        DrawModules();
        if (g_Info.Modules.size() > 1)
            DrawValue();
    }
    ImGui::End();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-game-info";
    info.DrawMenu = DrawMenu;
    return Overlay_Run(info);
}
