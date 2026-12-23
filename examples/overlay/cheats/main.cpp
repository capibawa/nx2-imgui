// finds values in the memory of the game, changes and freezes them

#include "cheats.h"
#include "imgui.h"
#include "install.h"
#include "overlay.h"
#include <stdio.h>
#include <string.h>

static constexpr float Width = 540.0f, MaxHeight = 640.0f, PadWidth = 280.0f, RowHeight = 34.0f;
static constexpr ImU32 MainColor = IM_COL32(30, 120, 220, 255);
static constexpr int   ShownRows = 5;

static constexpr struct { CheatType Type; const char* Name; } Types[] =
{
    { CheatType_Int,   "Whole number" },
    { CheatType_Float, "Decimal number" },
    { CheatType_Short, "Whole number, 2 bytes" },
    { CheatType_Byte,  "Whole number, 1 byte" },
};

static struct
{
    int  Type; // in the list above
    bool HasMatches;
    u64  InstalledFor; // the program id it was checked for
    bool IsInstalled, WasRemoved, HasError;
    int  RemovedCount;
} g_Menu;

// for a search, or to change a value
static struct
{
    bool      Open;
    bool      IsNew; // the first key replaces the text
    u32       Value; // until then. the text can be rounded
    char      Text[16];
    CheatType Type;
    int       Edit; // -1 for a search
    u64       Address;
    bool      Freeze;
} g_Pad;

static bool MainButton(const char* label, ImVec2 size)
{
    ImGui::PushStyleColor(ImGuiCol_Button, MainColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(50, 140, 240, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(20, 100, 190, 255));
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(3);
    return pressed;
}

static void OpenSearchPad()
{
    g_Pad = {};
    g_Pad.Open = true;
    g_Pad.Type = Types[g_Menu.Type].Type;
    g_Pad.Edit = -1;
}

static void OpenEditPad(int edit, u64 address, CheatType type, u32 value, bool freeze)
{
    g_Pad = {};
    g_Pad.Open = g_Pad.IsNew = true;
    g_Pad.Value = value;
    g_Pad.Type = type;
    g_Pad.Edit = edit;
    g_Pad.Address = address;
    g_Pad.Freeze = freeze;
    Cheats_FormatValue(type, value, g_Pad.Text, sizeof(g_Pad.Text));
}

static void PressKey(char key)
{
    if (g_Pad.IsNew)
        g_Pad.Text[0] = 0;
    g_Pad.IsNew = false;
    const size_t length = strlen(g_Pad.Text);
    if (length == sizeof(g_Pad.Text) - 1)
        return;
    g_Pad.Text[length] = key;
    g_Pad.Text[length + 1] = 0;
}

static void DeleteKey()
{
    const size_t length = strlen(g_Pad.Text);
    if (length > 0)
        g_Pad.Text[g_Pad.IsNew ? 0 : length - 1] = 0;
    g_Pad.IsNew = false;
}

// text fields don't work in overlays
static bool DrawPad(u32* out)
{
    if (g_Pad.Open)
        ImGui::OpenPopup("pad");
    g_Pad.Open = false;
    // next to the window
    const ImVec2 pos = ImGui::GetWindowPos();
    const float right = pos.x + ImGui::GetWindowWidth() + 8.0f, screen = ImGui::GetIO().DisplaySize.x;
    ImGui::SetNextWindowPos(ImVec2(right + PadWidth < screen ? right : screen - PadWidth, pos.y), ImGuiCond_Appearing);
    if (!ImGui::BeginPopup("pad"))
        return false;

    bool done = false;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const ImVec2 key_size(76, 52), wide((key_size.x * 3 + gap) / 2, 52);
    ImGui::TextDisabled(g_Pad.Edit < 0 ? "Search for" : "Change to");
    ImGui::PushFont(nullptr, 30.0f);
    if (g_Pad.IsNew)
        ImGui::TextDisabled("%s", g_Pad.Text);
    else
        ImGui::Text("%s_", g_Pad.Text);
    ImGui::PopFont();

    static constexpr char keys[][2] = { "7", "8", "9", "4", "5", "6", "1", "2", "3", "-", "0", "." };
    for (int i = 0; i < IM_COUNTOF(keys); i++)
    {
        if (i % 3 != 0)
            ImGui::SameLine();
        ImGui::BeginDisabled((keys[i][0] == '.' && g_Pad.Type != CheatType_Float) || (keys[i][0] == '-' && g_Pad.Type < CheatType_Int));
        if (ImGui::Button(keys[i], key_size))
            PressKey(keys[i][0]);
        ImGui::EndDisabled();
        if (i == 4 && ImGui::IsWindowAppearing())
            ImGui::SetItemDefaultFocus();
    }
    if (g_Pad.Edit >= 0)
        ImGui::Checkbox("Freeze", &g_Pad.Freeze);
    if (ImGui::Button("Delete", wide))
        DeleteKey();
    ImGui::SameLine();
    // after all keys, or the message below flashes up
    *out = g_Pad.Value;
    const bool is_valid = g_Pad.IsNew || Cheats_ParseValue(g_Pad.Type, g_Pad.Text, out);
    ImGui::BeginDisabled(!is_valid);
    if (MainButton(g_Pad.Edit < 0 ? "Search" : "Change", wide))
    {
        done = true;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    if (!is_valid && g_Pad.Text[0] != 0 && strcmp(g_Pad.Text, "-") != 0)
        ImGui::TextDisabled("Not possible for this type");
    ImGui::EndPopup();
    return done;
}

static void DrawError()
{
    if (g_Menu.HasError)
        ImGui::TextWrapped("That didn't work, see /logs/nx2-imgui-cheats.log");
}

static void DrawNoGame()
{
    ImGui::TextWrapped("Start a Switch 2 game, then open this menu again.");
    ImGui::Separator();
    ImGui::TextWrapped("Don't need cheats anymore, or a game doesn't start?");
    if (ImGui::Button("Remove from all games"))
    {
        g_Menu.RemovedCount = Install_RemoveAll(CheatHelper);
        g_Menu.HasError = g_Menu.RemovedCount < 0;
        g_Menu.WasRemoved = !g_Menu.HasError;
    }
    if (g_Menu.WasRemoved)
        ImGui::Text(g_Menu.RemovedCount == 1 ? "Removed from 1 game" : "Removed from %d games", g_Menu.RemovedCount);
    DrawError();
}

static void DrawInstall(const Cheats& cheats)
{
    if (g_Menu.InstalledFor != cheats.ProgramId)
    {
        g_Menu.InstalledFor = cheats.ProgramId;
        g_Menu.IsInstalled = Install_IsInstalled(cheats.ProgramId, CheatHelper);
    }
    if (g_Menu.IsInstalled)
    {
        ImGui::TextWrapped("Almost done. Close the game and start it again to use cheats.");
        return;
    }
    const bool is_old = cheats.State == CheatsState_OldHelper;
    ImGui::TextWrapped(is_old ? "The helper in this game is from another version of this plugin." : "Cheats need a small helper in this game. You only have to add it once.");
    ImGui::TextWrapped("Don't play online with it.");
    if (MainButton(is_old ? "Replace it" : "Add to this game", ImVec2(Width, 44)))
    {
        g_Menu.IsInstalled = Install_Add(cheats.ProgramId, CheatHelper);
        g_Menu.HasError = !g_Menu.IsInstalled;
    }
    DrawError();
}

static void StartSearch(Cheats& cheats, CheatSearch search, u32 value)
{
    cheats.Command.Search = search;
    cheats.Command.Type = Types[g_Menu.Type].Type;
    cheats.Command.Value = value;
    cheats.Command.SearchId++;
    g_Menu.HasMatches = true;
    Cheats_Send();
}

static void DrawNewSearch()
{
    ImGui::TextWrapped("Enter a number you see in the game, like your money or health.");
    ImGui::SetNextItemWidth(Width);
    if (ImGui::BeginCombo("##type", Types[g_Menu.Type].Name))
    {
        for (int i = 0; i < IM_COUNTOF(Types); i++)
            if (ImGui::Selectable(Types[i].Name, i == g_Menu.Type))
                g_Menu.Type = i;
        ImGui::EndCombo();
    }
    if (MainButton("Enter the number", ImVec2(Width, 44)))
        OpenSearchPad();
}

// the one that has this address already, or an empty one, or -1
static int FindEdit(const CheatCommand& command, u64 address)
{
    int empty = -1;
    for (int i = 0; i < CheatEditCount; i++)
    {
        if (command.Edits[i].Address == address)
            return i;
        if (empty < 0 && command.Edits[i].Address == 0)
            empty = i;
    }
    return empty;
}

static void DrawMatches(const Cheats& cheats)
{
    const CheatStatus& status = cheats.Status;
    const CheatCommand& command = cheats.Command;
    ImGui::Text("Tap one to change it. If nothing happens in the game, try the next one.");
    const int rows = status.KeptCount < ShownRows ? status.KeptCount : ShownRows;
    ImGui::BeginChild("matches", ImVec2(Width, rows * RowHeight + 2 * ImGui::GetStyle().WindowPadding.y), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.0f, 0.5f));
    for (u32 i = 0; i < status.KeptCount; i++)
    {
        const CheatMatch& match = status.Shown[i];
        const int edit = FindEdit(command, match.Address);
        char value[16], label[64];
        Cheats_FormatValue(command.Type, match.Value, value, sizeof(value));
        snprintf(label, sizeof(label), "%-16s%lX###%u", value, (unsigned long)match.Address, i);
        ImGui::BeginDisabled(edit < 0);
        if (ImGui::Selectable(label, edit >= 0 && command.Edits[edit].Address != 0, ImGuiSelectableFlags_None, ImVec2(0, RowHeight)))
            OpenEditPad(edit, match.Address, command.Type, match.Value, command.Edits[edit].Address != 0 && command.Edits[edit].Frozen);
        ImGui::EndDisabled();
    }
    ImGui::PopStyleVar(2);
    ImGui::EndChild();
}

static void DrawResults(Cheats& cheats)
{
    const CheatStatus& status = cheats.Status;
    if (Cheats_IsSearching())
    {
        char text[32];
        snprintf(text, sizeof(text), "Searching, %u MB", status.SearchedMb);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, MainColor);
        ImGui::ProgressBar(-(float)ImGui::GetTime(), ImVec2(Width, 44), text);
        ImGui::PopStyleColor();
        ImGui::TextDisabled("The game has to be running, not paused by the HOME menu.");
        if (ImGui::Button("Start over", ImVec2(Width, 44)))
            g_Menu.HasMatches = false;
        return;
    }
    if (status.MatchCount == 0)
        ImGui::TextWrapped("Nothing found. Start over, maybe with another type of number.");
    else if (status.KeptCount <= CheatShownCount)
        DrawMatches(cheats);
    else
    {
        ImGui::Text("Found in %u places, that's too many.", status.MatchCount);
        ImGui::TextWrapped("Change the number in the game, then enter the new one.");
        if (status.MatchCount > status.KeptCount)
            ImGui::TextWrapped("Not all of them were kept. If it isn't found later, start over with a rarer number.");
    }

    const float gap = ImGui::GetStyle().ItemSpacing.x;
    if (status.MatchCount > 0)
    {
        if (MainButton("Enter the new number", ImVec2((Width - gap) * 0.65f, 44)))
            OpenSearchPad();
        ImGui::SameLine();
    }
    if (ImGui::Button("Start over", ImVec2(status.MatchCount > 0 ? (Width - gap) * 0.35f : Width, 44)))
        g_Menu.HasMatches = false;
    if (status.MatchCount == 0)
        return;
    ImGui::TextDisabled("Or say what happened to it:");
    static constexpr struct { const char* Name; CheatSearch Search; } searches[] =
    {
        { "Went up", CheatSearch_Increased }, { "Went down", CheatSearch_Decreased }, { "Changed", CheatSearch_Changed }, { "Same", CheatSearch_Unchanged },
    };
    for (const auto& [name, search] : searches)
    {
        if (search != searches[0].Search)
            ImGui::SameLine();
        if (ImGui::Button(name, ImVec2((Width - 3 * gap) / 4, 0)))
            StartSearch(cheats, search, 0);
    }
}

static void DrawEdits(Cheats& cheats)
{
    int count = 0;
    for (int i = 0; i < CheatEditCount; i++)
    {
        CheatEdit& edit = cheats.Command.Edits[i];
        if (edit.Address == 0)
            continue;
        if (count++ == 0)
            ImGui::SeparatorText("Your cheats");
        ImGui::PushID(i);
        const u32 current = Cheats_GetValue(i);
        char value[16], label[32];
        Cheats_FormatValue(edit.Type, current, value, sizeof(value));
        snprintf(label, sizeof(label), "%s###value", value);
        if (ImGui::Button(label, ImVec2(170, 0)))
            OpenEditPad(i, edit.Address, edit.Type, current, edit.Frozen);
        ImGui::SameLine();
        bool frozen = edit.Frozen;
        if (ImGui::Checkbox("Freeze", &frozen))
        {
            edit.Value = current;
            edit.Frozen = frozen;
            Cheats_Send();
        }
        ImGui::SameLine(0, 20);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%lX", (unsigned long)edit.Address);
        ImGui::SameLine(Width - 100 + ImGui::GetStyle().WindowPadding.x);
        if (ImGui::Button("Remove", ImVec2(100, 0)))
        {
            edit.Address = 0;
            Cheats_Send();
        }
        ImGui::PopID();
    }
    if (count == CheatEditCount)
        ImGui::TextDisabled("Remove one to add another");
}

static void DrawReady(Cheats& cheats)
{
    if (R_FAILED(cheats.Status.Error))
    {
        ImGui::TextWrapped("The helper can't run in this game: 0x%x", cheats.Status.Error);
        return;
    }
    if (g_Menu.HasMatches)
        DrawResults(cheats);
    else
        DrawNewSearch();
    DrawEdits(cheats);

    u32 value;
    if (!DrawPad(&value))
        return;
    if (g_Pad.Edit < 0)
    {
        StartSearch(cheats, g_Menu.HasMatches ? CheatSearch_Value : CheatSearch_New, value);
        return;
    }
    CheatEdit& edit = cheats.Command.Edits[g_Pad.Edit];
    edit.Address = g_Pad.Address;
    edit.Type = g_Pad.Type;
    edit.Value = value;
    edit.Frozen = g_Pad.Freeze;
    edit.WriteId++;
    Cheats_Send();
}

static void DrawMenu()
{
    static u64 known_pid;
    const u64 pid = Overlay_GetStatus().GamePid;
    if (pid != known_pid)
        g_Menu = {};
    known_pid = pid;

    Cheats& cheats = Cheats_Update(pid);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 12));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 7));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
    ImGui::SetNextWindowPos(ImVec2(20, 40), ImGuiCond_Once);
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, MaxHeight));
    if (ImGui::Begin("Cheats", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::Dummy(ImVec2(Width, 0));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + Width);
        // between a checkbox and its label
        ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(12, 4));
        // so that a pad that was open doesn't come back in the next game
        ImGui::PushID((int)pid);
        switch (cheats.State)
        {
        case CheatsState_NoGame:    DrawNoGame(); break;
        case CheatsState_NoAccess:  ImGui::TextWrapped("Can't reach this game. It has to be a Switch 2 game, and kaiHEN's attach module has to be on."); break;
        case CheatsState_NoHelper:
        case CheatsState_OldHelper: DrawInstall(cheats); break;
        case CheatsState_Ready:     DrawReady(cheats); break;
        }
        ImGui::PopID();
        ImGui::PopStyleVar();
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
    ImGui::PopStyleVar(4);
}

int main()
{
    OverlayInfo info = {};
    info.Name = "nx2-imgui-cheats";
    info.DrawMenu = DrawMenu;
    return Overlay_Run(info);
}
