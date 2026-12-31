// notes for each game, which are still there the next time

#include "imgui.h"
#include "nx2-imgui/mod.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <stdio.h>
#include <string.h>

struct Note { char Text[64]; };
static constexpr int MaxNotes = 32;
static ImVector<Note> g_Notes;
static char g_Path[64], g_Temporary[72];
static bool g_IsShown = true, g_HasSaveFailed, g_CanSaveNotes; // or it would replace a file that couldn't be read

static bool LoadNotes()
{
    u64 id = 0, size;
    svcGetInfo(&id, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0);
    snprintf(g_Path, sizeof(g_Path), "/config/nx2-imgui-notes/%016lx.txt", id);
    snprintf(g_Temporary, sizeof(g_Temporary), "%s.tmp", g_Path);
    static char text[0x1000];
    Result rc = Mod_ReadFile(g_Path, text, sizeof(text) - 1, &size);
    // it's still there if saving was cut off
    if (rc == Mod_FileNotFound)
        rc = Mod_ReadFile(g_Temporary, text, sizeof(text) - 1, &size);
    if (rc == Mod_FileNotFound)
        return true;
    if (R_FAILED(rc) || size >= sizeof(text))
    {
        Overlay_Log("can't read %s: 0x%x", g_Path, rc);
        return false;
    }
    for (const char* line = strtok(text, "\r\n"); line != nullptr; line = strtok(nullptr, "\r\n"))
    {
        Note note;
        // the rest of it would be gone after the next change
        if (snprintf(note.Text, sizeof(note.Text), "%s", line) >= (int)sizeof(note.Text))
        {
            Overlay_Log("a note in %s is too long: %s", g_Path, note.Text);
            return false;
        }
        g_Notes.push_back(note);
    }
    return true;
}

static void SaveNotes()
{
    if (!g_CanSaveNotes)
        return;
    ImGuiTextBuffer text;
    for (const Note& note : g_Notes)
        text.appendf("%s\n", note.Text);
    g_HasSaveFailed = !Overlay_ReplaceFile(g_Path, g_Temporary, text.c_str(), text.size());
}

static void Start()
{
    static bool was_started;
    if (was_started)
        return;
    was_started = true;
    char text[64];
    int is_shown;
    const bool has_loaded = Overlay_LoadSettings(text, sizeof(text));
    if (has_loaded && sscanf(text, "shown = %d", &is_shown) == 1)
        g_IsShown = is_shown != 0;
    Overlay_SetHudShown(g_IsShown);
    g_CanSaveNotes = has_loaded && LoadNotes();
}

static void DrawHud()
{
    Start();
    if (!g_IsShown || g_Notes.empty())
        return;
    Theme::BeginHud("Notes hud", 1, 0);
    for (const Note& note : g_Notes)
        ImGui::TextUnformatted(note.Text);
    Theme::EndHud();
}

static void DrawMenu()
{
    Start();
    ImGui::SetNextWindowPos(ImVec2(40, 40), ImGuiCond_Once);
    Theme::BeginWindow("Notes");
    static constexpr float button_width = 90;
    float width = 440;
    for (const Note& note : g_Notes)
        width = ImMax(width, ImGui::CalcTextSize(note.Text).x + Theme::Gap + button_width);
    static Note note;
    ImGui::BeginDisabled(g_Notes.Size >= MaxNotes);
    ImGui::SetNextItemWidth(width);
    if (ImGui::InputTextWithHint("##New note", "New note", note.Text, sizeof(note.Text), ImGuiInputTextFlags_EnterReturnsTrue) && note.Text[0] != 0)
    {
        g_Notes.push_back(note);
        note = {};
        SaveNotes();
    }
    ImGui::EndDisabled();
    Theme::Settings rows(width);
    int removed = -1; // the next note gets its id, so that has to wait until all are drawn
    for (int i = 0; i < g_Notes.Size; i++)
    {
        ImGui::PushID(i);
        rows.Controls(g_Notes[i].Text, button_width, [&]
        {
            if (Theme::ConfirmButton("Remove", ImVec2(button_width, 0)))
                removed = i;
        });
        ImGui::PopID();
    }
    if (removed >= 0)
    {
        g_Notes.erase(g_Notes.Data + removed);
        SaveNotes();
    }
    if (!g_CanSaveNotes || g_HasSaveFailed)
        Theme::Message(g_CanSaveNotes ? "Can't save that" : "Can't read the notes or save new ones", width, Mod_GetLog(), Theme::ErrorColor);
    ImGui::Spacing();
    // or it looks like another note
    Theme::Footer([&]
    {
        // a footer has space for buttons, and a row is higher than them
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - (Theme::Settings::Height - Theme::ControlHeight) / 2);
        if (!Theme::Settings(width).Switch("Show during the game", &g_IsShown))
            return;
        Overlay_SetHudShown(g_IsShown);
        g_HasSaveFailed = !Overlay_SaveSettings(g_IsShown ? "shown = 1\n" : "shown = 0\n");
    });
    Theme::EndWindow();
}

int main() { return Overlay_Run({ .Name = "nx2-imgui-notes", .OnDrawMenu = DrawMenu, .OnDrawHud = DrawHud }); }
