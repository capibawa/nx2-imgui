// plays wav files. for your own app, copy wav.h and player.h

#include "../common/app.h"
#include "../common/widgets.h"
#include "../file-picker/file_picker.h"
#include "player.h"
#include <array>
#include <stdlib.h>
#include <utility>

// together as wide as the window's content, 928
static constexpr int BarCount = 90;
static constexpr float BarSpace = 10, BarWidth = 6, WaveSpace = 16;

struct Viewer
{
    SoundPlayer                 Player;
    FilePicker                  Picker;
    std::string                 Path, Error;
    int                         Rate = 1;
    std::array<float, BarCount> Peaks; // the loudest sample in each part of the sound, up to 1
    bool                        IsFailed = false; // only in the first frame after it
    bool                        IsSeeking = false;
    float                       NewPosition = 0;

    void Open(const char* path)
    {
        Path = path;
        Sound sound;
        Error = LoadWav(path, &sound);
        IsFailed = !Error.empty();
        App::Check(Player.SetSound(sound));
        Rate = std::max(sound.Rate, 1);
        Peaks = {};
        for (size_t i = 0; i < sound.Samples.size(); i++)
        {
            float& peak = Peaks[i * BarCount / sound.Samples.size()];
            peak = std::max(peak, abs(sound.Samples[i]) / 32768.0f);
        }
    }
};

// also a slider for the position
static void DrawWave(Viewer& viewer, float height)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const int length = viewer.Player.Length;
    float position = viewer.IsSeeking ? viewer.NewPosition : length == 0 ? 0 : (float)viewer.Player.GetPosition() / length;
    ImGui::PushStyleVarY(ImGuiStyleVar_FramePadding, (height - ImGui::GetFontSize()) / 2);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 2 * (WaveSpace - 2)); // it goes from the first to the last bar
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, 0);
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, 0);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImGui::GetColorU32(ImGuiCol_FrameBgHovered)); // or all of it gets bright while it's held
    ImGui::SetNextItemWidth(width);
    ImGui::BeginDisabled(length == 0);
    ImGui::SliderFloat("##Position", &position, 0, 1, "", ImGuiSliderFlags_NoInput);
    ImGui::EndDisabled();
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(2);
    // not while it moves, or the sound would start again in each frame
    if (ImGui::IsItemDeactivatedAfterEdit())
        viewer.Player.Seek(position * length);
    viewer.IsSeeking = ImGui::IsItemActive();
    viewer.NewPosition = position;

    ImDrawList* list = ImGui::GetWindowDrawList();
    const float center = pos.y + height / 2;
    if (!viewer.Error.empty())
    {
        const ImVec2 size = ImGui::CalcTextSize(viewer.Error.c_str());
        list->AddText(ImVec2(pos.x + ImFloor((width - size.x) / 2), center - size.y / 2), Theme::ErrorColor, viewer.Error.c_str());
        return;
    }
    const ImU32 played_color = ImGui::GetColorU32(ImGuiCol_SliderGrab), other_color = ImGui::GetColorU32(Theme::DimColor, 0.4f);
    for (int i = 0; i < BarCount; i++)
    {
        const float x = pos.x + WaveSpace + i * BarSpace;
        const float half = 2 + 2 * ImFloor(viewer.Peaks[i] * (height / 2 - WaveSpace - 2) / 2);
        const ImU32 color = i < position * BarCount ? played_color : other_color;
        list->AddRectFilled(ImVec2(x, center - half), ImVec2(x + BarWidth, center + half), color, BarWidth / 2);
    }
}

static std::string GetTimeText(int seconds)
{
    char text[32];
    snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
    return text;
}

static void DrawControls(Viewer& viewer)
{
    static constexpr ImVec2 button_size(120, 0);
    const float y = ImGui::GetCursorPosY();
    ImGui::SetCursorPosY(y + (Theme::Settings::Height - ImGui::GetFrameHeight()) / 2);
    SoundPlayer& player = viewer.Player;
    ImGui::BeginDisabled(player.Length == 0);
    // it stays the same button for imgui, or the controller's highlight would be gone
    if (player.IsPlaying())
    {
        if (Theme::Button("Pause###Play", button_size))
            player.Pause();
    }
    else if (Theme::MainButton("Play###Play", button_size))
        player.Play();
    ImGui::SetItemDefaultFocus();
    ImGui::EndDisabled();
    if (player.Length != 0)
    {
        ImGui::SameLine();
        const int position = viewer.IsSeeking ? viewer.NewPosition * player.Length : player.GetPosition();
        ImGui::TextUnformatted((GetTimeText(position / viewer.Rate) + " / " + GetTimeText(player.Length / viewer.Rate)).c_str());
    }

    static constexpr float width = 400;
    ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - width);
    ImGui::SetCursorPosY(y);
    float volume = player.Volume * 100;
    Theme::Settings(width).Slider("Volume", &volume, 0, 100, "%3.0f%%");
    player.Volume = volume / 100;
}

static void DrawWindow(Viewer& viewer)
{
    BeginLargeWindow("Sound");
    ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 16); // or the wave's highlight nearly touches the buttons
    if (std::exchange(viewer.IsFailed, false))
        ImGui::SetKeyboardFocusHere(); // what had the highlight could be disabled now
    if (Theme::ShortcutButton("Open a file", ImGuiKey_GamepadFaceUp, ImVec2(180, 0)))
        viewer.Picker.Open();
    ImGui::SameLine();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    FilePicker::DrawPath(ImVec2(pos.x, pos.y + ImGui::GetStyle().FramePadding.y), ImGui::GetContentRegionAvail().x, viewer.Path);
    ImGui::NewLine();
    DrawWave(viewer, ImGui::GetContentRegionAvail().y - Theme::Settings::Height - ImGui::GetStyle().ItemSpacing.y);
    DrawControls(viewer);
    ImGui::PopStyleVar();

    std::string path;
    if (viewer.Picker.Draw(&path))
    {
        viewer.Open(path.c_str());
        if (viewer.Error.empty())
            viewer.Player.Play();
    }
    Theme::EndWindow();
}

int main(int, char**)
{
    App app;
    app.Create();
    ImGui::GetStyle().Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.6f); // the default makes what is behind the dialog lighter
    App::Check(romfsInit());
    Viewer viewer;
    App::Check(viewer.Player.Create());
    viewer.Open("romfs:/music.wav");
    while (app.BeginFrame())
    {
        App::Check(viewer.Player.Update());
        DrawWindow(viewer);
        app.EndFrame();
    }
    viewer.Player.Destroy();
    romfsExit();
    app.Destroy();
    return 0;
}
