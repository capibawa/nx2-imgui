// lists the files that the game opens. a mod replaces rom:/a/b with its own file romfs/a/b

#include "../../../src/common/list_search.h"
#include "imgui.h"
#include "nx2-imgui/links.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <atomic>
#include <stdio.h>
#include <string.h>

// the game opens files on many threads. these can't use malloc or wait for each other, so each only adds its path here.
// the first letter is written last, and until then it's 0. once it's full, the log ends
static char                g_Paths[0x100000];
static std::atomic<size_t> g_Used;

static ImVector<const char*> g_Files, g_Shown; // each once, the latest at the end
static ImGuiStorage          g_Known;
static ImGuiTextFilter       g_Filter;

static void AddPath(const char* path)
{
    const size_t size = strlen(path) + 1;
    if (size == 1)
        return;
    const size_t start = g_Used.fetch_add(size);
    if (start + size > sizeof(g_Paths))
        return;
    memcpy(g_Paths + start + 1, path + 1, size - 1);
    __atomic_store_n(g_Paths + start, path[0], __ATOMIC_RELEASE);
}

static Result OnOpenFile(void** out, const char* path, int mode);
static Link g_OpenFile = { "_ZN2nn2fs8OpenFileEPNS0_10FileHandleEPKci", (void*)OnOpenFile };

static Result OnOpenFile(void** out, const char* path, int mode)
{
    AddPath(path);
    return ((decltype(OnOpenFile)*)g_OpenFile.Original)(out, path, mode);
}

static void ReadPaths()
{
    static size_t read;
    while (read < sizeof(g_Paths) && __atomic_load_n(g_Paths + read, __ATOMIC_ACQUIRE) != 0)
    {
        const char* path = g_Paths + read;
        read += strlen(path) + 1;
        const ImGuiID id = ImGui::GetID(path);
        if (g_Known.GetBool(id))
            continue;
        g_Known.SetBool(id, true);
        g_Files.push_back(path);
        if (g_Filter.PassFilter(path))
            g_Shown.push_back(path);
    }
}

static void DrawFiles()
{
    ImGuiListClipper clipper;
    clipper.Begin(g_Shown.Size);
    while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
            ImGui::TextUnformatted(g_Shown[g_Shown.Size - 1 - i]);
}

static void DrawMenu()
{
    PushTheme();
    BeginWindow("File Log");
    ReadPaths();
    static constexpr float width = 800, button_width = 100;
    if (ListSearch_DrawFilter(g_Filter, "Filter, such as sound or -.bin", width - button_width - Gap))
    {
        g_Shown.clear();
        for (const char* path : g_Files)
            if (g_Filter.PassFilter(path))
                g_Shown.push_back(path);
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear", ImVec2(button_width, 0)))
    {
        g_Files.clear();
        g_Shown.clear();
        g_Known.Clear();
    }
    ImGui::BeginChild("files", ImVec2(width, 400), ImGuiChildFlags_FrameStyle, ImGuiWindowFlags_HorizontalScrollbar);
    DrawFiles();
    if (g_Shown.empty())
        ImGui::TextDisabled(g_Files.empty() ? "No files yet" : "Nothing found");
    ImGui::EndChild();
    ImGui::SetItemDefaultFocus();
    char text[64] = "The game doesn't open files in a known way";
    const char* end = g_Used > sizeof(g_Paths) ? ", no space for more" : "";
    if (g_OpenFile.Original != nullptr && g_Filter.IsActive())
        snprintf(text, sizeof(text), "%d of %d files%s", g_Shown.Size, g_Files.Size, end);
    else if (g_OpenFile.Original != nullptr)
        snprintf(text, sizeof(text), "%d files%s", g_Files.Size, end);
    SmallHint(text);
    ImGui::End();
    PopTheme();
}

int main()
{
    Links_Replace(&g_OpenFile, 1, false);
    return Overlay_Run({ .DrawMenu = DrawMenu });
}
