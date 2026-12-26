// shows text files that are chosen in a dialog. for your own app, copy file_picker.h

#include "../common/app.h"
#include "../common/widgets.h"
#include "file_picker.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static constexpr off_t MaxSize = 4000000; // the window stands still while a file is read

struct Viewer
{
    FilePicker  Picker;
    std::string Path, Size, Text; // of the open file
    TextView    View;
};

// returns the text, or what is wrong with the file
static std::string ReadText(const char* path, std::string* out_size)
{
    const auto get_error = [] { return std::string("Can't read this file: ") + strerror(errno); };
    struct stat info;
    if (stat(path, &info) != 0)
    {
        out_size->clear();
        return get_error();
    }
    *out_size = FilePicker::GetSizeText(info.st_size);
    if (info.st_size > MaxSize)
        return "This file is larger than 4 MB";

    // not with fopen, which reads 1 KB at a time from the card
    const int file = open(path, O_RDONLY);
    if (file < 0)
        return get_error();
    std::string text(info.st_size, 0);
    const ssize_t size = read(file, text.data(), text.size());
    if (size < 0)
        text = get_error();
    else
        text.resize(size);
    close(file);
    if (text.find('\0') != std::string::npos)
        return "This isn't a text file";
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) // some editors mark utf-8 with it
        text.erase(0, 3);
    return text;
}

static void DrawPathAndSize(const std::string& path, const std::string& size)
{
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float size_x = pos.x + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(size.c_str()).x;
    FilePicker::DrawPath(ImVec2(pos.x, pos.y + style.FramePadding.y), size_x - style.ItemSpacing.x - pos.x, path);
    ImGui::SetCursorScreenPos(ImVec2(size_x, pos.y));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(size.c_str());
}

static void DrawWindow(Viewer& viewer)
{
    BeginLargeWindow("File Picker");
    ImGui::SetNextItemShortcut(ImGuiKey_GamepadFaceUp);
    ImGui::PushStyleColor(ImGuiCol_Button, MainColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, MainHoveredColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, MainActiveColor);
    if (IconButton("Open a file", 180, 0xE0E2)) // x
        viewer.Picker.Open();
    ImGui::PopStyleColor(3);
    ImGui::SameLine();
    if (viewer.Path.empty())
        ImGui::TextDisabled("Text files up to 4 MB");
    else
    {
        DrawPathAndSize(viewer.Path, viewer.Size);
        if (viewer.View.IsNew)
            ImGui::SetNextWindowFocus(); // the stick scrolls what has the focus
        viewer.View.Draw(viewer.Text);
    }
    if (viewer.Picker.Draw(&viewer.Path))
    {
        viewer.Text = ReadText(viewer.Path.c_str(), &viewer.Size);
        viewer.View.Reset();
    }
    ImGui::End();
}

int main(int, char**)
{
    App app;
    app.Create();
    ImGui::GetStyle().Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.6f); // the default makes what is behind the dialog lighter
    Viewer viewer;
    while (app.BeginFrame())
    {
        PushTheme();
        DrawWindow(viewer);
        PopTheme();
        app.EndFrame();
    }
    app.Destroy();
    return 0;
}
