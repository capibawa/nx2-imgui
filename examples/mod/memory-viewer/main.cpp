// browses the game's memory, and shows where something of your own is

#include "nx2-imgui/memory_viewer.h"
#include "imgui.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"

// in your mod, this could be an object of the game
struct Player { int Money; float Speed; const char* Name; };
static Player g_Player = { 500, 1.5f, "Player 1" };

static void DrawMenu()
{
    static bool shows_memory;
    ImGui::SetNextWindowPos(ImVec2(40, 40), ImGuiCond_Once);
    Theme::BeginWindow("Player");
    Theme::AlignFirstText();
    static constexpr float name_width = 80;
    Theme::Label("Money", name_width);
    ImGui::Text("%d", g_Player.Money);
    Theme::Label("Speed", name_width);
    ImGui::Text("%g", g_Player.Speed);
    Theme::Label("Name", name_width);
    ImGui::TextUnformatted(g_Player.Name);
    ImGui::Spacing();
    if (Theme::Button("Show in memory"))
    {
        MemoryViewer_GoTo(&g_Player);
        shows_memory = true;
    }
    Theme::EndWindow();

    if (!shows_memory)
        return;
    ImGui::SetNextWindowPos(ImVec2(320, 40), ImGuiCond_Once);
    MemoryViewer_Draw();
}

int main() { return Overlay_Run({ .OnDrawMenu = DrawMenu }); }
