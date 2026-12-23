// shows the imgui demo on top of games

#include "imgui.h"
#include "overlay.h"

static void DrawMenu()
{
    const OverlayStatus& status = Overlay_GetStatus();
    ImGui::SetNextWindowPos(ImVec2(20, 100), ImGuiCond_Once);
    if (ImGui::Begin("nx2-imgui overlay", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::Text("%s, %dx%d", status.Handheld ? "Handheld" : "Docked", status.Width, status.Height);
        ImGui::Text("Redraws per second: %.0f", status.Redraws);
        ImGui::Text("UI %.2f ms, draw %.2f ms, present %.2f ms", status.UiMs, status.DrawMs, status.PresentMs);
        ImGui::Text("Close: ZL + ZR + -");
        if (ImGui::Button("Stop the plugin"))
            Overlay_Stop();
    }
    ImGui::End();

    ImGui::SetNextWindowPos(ImVec2(600, 20), ImGuiCond_Once);
    ImGui::SetNextWindowSize(ImVec2(660, 680), ImGuiCond_Once);
    ImGui::ShowDemoWindow();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-demo";
    info.MenuCombo = HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Minus;
    info.DrawMenu = DrawMenu;
    return Overlay_Run(info);
}
