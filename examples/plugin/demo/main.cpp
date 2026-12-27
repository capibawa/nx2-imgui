// shows the imgui demo on top of games, as a plugin or as a mod

#include "imgui.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <stdio.h>

// in a plugin, the menu's font already has the system fonts for characters that imgui's font doesn't have.
// this adds them as a font of their own, so that the style editor has the same fonts as in the demo app
static void AddSharedFont()
{
    ImFontAtlas* fonts = ImGui::GetIO().Fonts;
    const ImFont* menu_font = fonts->Fonts[0];
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    config.PixelSnapH = true;
    snprintf(config.Name, sizeof(config.Name), "Nintendo shared font");
    for (int i = 1; i < menu_font->Sources.Size; i++)
    {
        const ImFontConfig* source = menu_font->Sources[i];
        fonts->AddFontFromMemoryTTF(source->FontData, source->FontDataSize, 18.0f, &config);
        config.MergeMode = true;
    }
}

static void DrawMenu()
{
    static bool has_shared_font;
    if (!has_shared_font)
        AddSharedFont();
    has_shared_font = true;

    const OverlayStatus& status = Overlay_GetStatus();
    ImGui::SetNextWindowPos(ImVec2(20, 100), ImGuiCond_Once);
    Theme::Push();
    if (Theme::BeginWindow("nx2-imgui overlay"))
    {
        Theme::AlignFirstText();
        ImGui::Text("%s, %dx%d", status.Handheld ? "Handheld" : "Docked", status.Width, status.Height);
        ImGui::Text("Redraws per second: %.0f", status.Redraws);
        ImGui::Text("UI %.2f ms, draw %.2f ms, present %.2f ms", status.UiMs, status.DrawMs, status.PresentMs);
        if (ImGui::Button("Stop"))
            Overlay_Stop();
    }
    ImGui::End();
    Theme::Pop();

    ImGui::SetNextWindowPos(ImVec2(600, 20), ImGuiCond_Once);
    ImGui::SetNextWindowSize(ImVec2(660, 680), ImGuiCond_Once);
    ImGui::ShowDemoWindow();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-demo";
    info.Title = "ImGui Demo";
    info.Version = APP_VERSION;
    info.Author = "capibawa";
    info.Repository = "github.com/capibawa/nx2-imgui";
    info.OnDrawMenu = DrawMenu;
    return Overlay_Run(info);
}
