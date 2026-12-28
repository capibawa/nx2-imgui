// shows what game.h can find out about the running game, and reads a value from its memory

#include "imgui.h"
#include "nx2-imgui/game.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <stdio.h>
#include <string>

static constexpr float Width = 640, ValueX = 200;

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
    for (size_t i = 0; i < g_Info.Modules.size(); i++)
    {
        const GameModule& module = g_Info.Modules[i];
        const float end = ImGui::GetCursorPosX() + Width;
        Theme::Label(GetModuleName(i), ValueX);
        ImGui::Text("%lX", module.Start);
        ImGui::SameLine();
        Theme::TextRight(Theme::GetSizeText(module.End - module.Start).c_str(), end - ImGui::GetCursorPosX());
    }
}

static void DrawValue()
{
    static u64 offset;
    Theme::Settings(Width).Field("Offset from main", Width - ValueX, [](const char* id)
    {
        return ImGui::InputScalar(id, ImGuiDataType_U64, &offset, nullptr, nullptr, "%lX", ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase);
    });
    Theme::Label("Value", ValueX);
    // not open for longer than needed. the console can freeze when the game is closed, and other plugins need the connection
    Game game;
    if (R_FAILED(game.Open(g_Info.Pid)))
        return Theme::TextColored(Theme::ErrorColor, "Can't reach the game");
    u32 value;
    const bool is_read = game.Read(g_Info.Modules[1].Start + offset, &value, sizeof(value));
    game.Close();
    game.Disconnect();
    if (is_read)
        ImGui::Text("%u (0x%08X)", value, value);
    else
        ImGui::TextDisabled("There is nothing to read");
}

static void DrawMenu()
{
    // an error can be gone the next time, other programs use the same services
    if (const u64 pid = Overlay_GetStatus().GamePid; pid != g_Info.Pid || R_FAILED(g_Info.Error))
        ReadInfo(pid);
    Theme::BeginWindow("Game Info");
    if (g_Info.Pid == 0)
        Theme::Header({ .Name = "No game is running", .Text = "Start one to see its IDs and modules", .HasDot = true }, Width);
    else if (R_FAILED(g_Info.Error))
    {
        char text[32];
        snprintf(text, sizeof(text), "Error 0x%x", g_Info.Error);
        Theme::Header({ .Name = "Can't read the game", .Text = text, .Color = Theme::ErrorColor, .HasDot = true }, Width);
    }
    else
    {
        Theme::AlignFirstText();
        Theme::Label("Title ID", ValueX);
        ImGui::Text("%016lX", g_Info.TitleId);
        Theme::Label("Build ID", ValueX);
        ImGui::TextUnformatted(g_Info.BuildId.empty() ? "Not found" : g_Info.BuildId.c_str());
        Theme::Separator();
        DrawModules();
        if (g_Info.Modules.size() > 1)
        {
            Theme::Separator();
            DrawValue();
        }
    }
    Theme::EndWindow();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-game-info";
    info.Title = "Game Info";
    info.OnDrawMenu = DrawMenu;
    return Overlay_Run(info);
}
