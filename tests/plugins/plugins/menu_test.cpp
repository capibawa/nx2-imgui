// presses the buttons of the plugin manager, with a fake hen and a folder on the pc

#include "../../check.h"
#define main RunPlugin
#include "../../../plugins/plugins/main.cpp"
#undef main
#include "imgui_internal.h"
#include "log.h"
#include "ui.h"
#include <map>
#include <stdlib.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

#define FOLDER "sdmc:/kaihen/plugins"

static struct
{
    std::map<std::string, HenState> States;
    std::string     Asked;
    HenActionType   Action;
    HenActionStatus Status;
    Result          Error, RunError, CommitError;
    int             OpenSessions, OpenedSessions;
    bool            IsSlow; // then it only answers when Answer() is called
} g_Hen;
static ThreadFunc g_Thread;
static constexpr u64 OwnId = 5;
static u64 g_Ns = 1000000000;

u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
Result fsInitialize() { return 0; }
void fsExit() {}
Result fsdevMountSdmc() { return 0; }
Result fsdevGetLastResult() { return 0; }
Result fsdevCommitDevice(const char*) { return g_Hen.CommitError; }
Result fsdevUnmountAll() { return 0; }
Result Overlay_Run(const OverlayInfo&) { return 0; }
static int g_Backs;
void Overlay_GoBack() { g_Backs++; }
Result svcGetInfo(u64* out, u32 id, Handle, u64) { *out = id == InfoType_TotalMemorySize ? 100 << 20 : 10 << 20; return 0; }
void serviceClose(Service*) { g_Hen.OpenSessions--; }
Result svcGetProcessId(u64* out, Handle) { *out = OwnId; return 0; }
Result Link_OpenHen(Service*) { g_Hen.OpenSessions++; g_Hen.OpenedSessions++; return 0; }
Result fakeServiceDispatchOut(Service*, u32 id, void* out)
{
    if (id != HenCommand_GetActionStatus)
        return HenResult_UnknownCommand;
    memcpy(out, &g_Hen.Status, sizeof(g_Hen.Status));
    return 0;
}
Result serviceDispatchImpl(Service*, u32 id, const void* in, size_t, void* out, size_t, ServiceDispatchParams)
{
    if (id == HenCommand_RunAction)
    {
        HenAction action;
        memcpy(&action, in, sizeof(action));
        g_Hen.Asked = action.Name.name;
        g_Hen.Action = action.Type;
        g_Hen.Status = {};
        return g_Hen.RunError;
    }
    if (id != HenCommand_GetProcess)
        return HenResult_UnknownCommand;
    const auto state = g_Hen.States.find((const char*)in);
    const u64 process_id = strcmp((const char*)in, "renamed") == 0 ? OwnId : OwnId + 1;
    const HenProcess process = { state != g_Hen.States.end() ? process_id : 0, state != g_Hen.States.end() ? state->second : HenState_Stopped, 0 };
    memcpy(out, &process, sizeof(process));
    return g_Hen.Error;
}

Result threadCreate(Thread*, ThreadFunc entry, void*, void*, size_t, int, int) { g_Thread = entry; return 0; }
Result threadWaitForExit(Thread*) { return 0; }
Result threadClose(Thread*) { return 0; }
static void Answer()
{
    if (const ThreadFunc run = std::exchange(g_Thread, nullptr))
        run(nullptr);
}
Result threadStart(Thread*)
{
    if (!g_Hen.IsSlow)
        Answer();
    return 0;
}

static void Finish(Result rc, HenState state)
{
    g_Hen.Status = { .Phase = HenActionPhase_Finished, .Error = rc };
    g_Hen.States[g_Hen.Asked] = state;
}

static bool Exists(const char* path) { return access(path, F_OK) == 0; }

static bool WriteFile(const char* path, const char* text)
{
    FILE* f = fopen(path, "w");
    return f != nullptr && fputs(text, f) >= 0 && fclose(f) == 0;
}

static void AddFolder(const std::string& name)
{
    const std::string folder = FOLDER "/" + name;
    mkdir(folder.c_str(), 0700);
    WriteFile((folder + "/" + name + ".nso").c_str(), "");
}

static void Frame(const InputState& in)
{
    g_Ns += 50000000;
    Ui_Draw(in, { .Width = 1920, .Height = 1080 }, DrawMenu);
    for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
        texture->SetStatus(ImTextureStatus_OK);
}

static void Frames(int count)
{
    while (count-- > 0)
        Frame({});
}

static void Reopen()
{
    Manager_Open();
    Frames(3);
}

static ImGuiWindow* GetList()
{
    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
        if (strncmp(window->Name, "Plugin Manager/list", 19) == 0)
            return window;
    return nullptr;
}

static void Press(const char* plugin, const char* label)
{
    g_Hen.Asked.clear();
    ImGui::ActivateItemByID(ImHashStr(label, 0, ImHashStr(plugin, 0, GetList()->ID)));
    Frames(10);
}

static void PressButton(u64 button)
{
    Frame({ .Buttons = button });
    Frames(3);
}
static bool HasFocus(const char* plugin, const char* label) { return ImGui::GetCurrentContext()->NavId == ImHashStr(label, 0, ImHashStr(plugin, 0, GetList()->ID)); }

static bool HasColor(ImU32 color)
{
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawVert& vtx : list->VtxBuffer)
            if (vtx.col == color)
                return true;
    return false;
}

static const ListedPlugin* Find(const char* name)
{
    const Manager& m = Manager_Update();
    for (int i = 0; i < m.Count; i++)
        if (strcmp(m.Plugins[i].Name.name, name) == 0)
            return &m.Plugins[i];
    return nullptr;
}

int main()
{
    Log_SetName("test");
    char folder[] = "/tmp/plugins_test.XXXXXX";
    if (mkdtemp(folder) == nullptr || chdir(folder) != 0)
        return 1;
    for (const char* path : { "sdmc:", "sdmc:/kaihen" })
        mkdir(path, 0700);
    Ui_Init();
    Reopen();
    Check(!Manager_Update().CanRead, "it says when there is no folder");

    mkdir(FOLDER, 0700);
    for (const char* name : { "nx2-imgui", "renamed", "b", "A", "layeredfs", ".hidden", "__MACOSX" })
        AddFolder(name);
    mkdir(FOLDER "/A/flags", 0700);
    WriteFile(FOLDER "/A/flags/manual.flag", "");
    WriteFile(FOLDER "/new.nso", "");
    WriteFile(FOLDER "/B.nso", "");
    WriteFile(FOLDER "/readme.txt", "");
    WriteFile("sdmc:/kaihen/plugin-status.txt", "nx2-imgui: running; HEN lists its service\nA: not started: flags/manual.flag (started by hand only)\nb: failed to start (stage 00000008, result 0x0000075c)\nnew: not started: no <name>.nso in its folder\n");
    g_Hen.States = { { "nx2-imgui", HenState_Running }, { "renamed", HenState_Running } };
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32_BLACK);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    Reopen();
    Check(HasColor(Theme::Detail::MenuColor) && HasColor(Theme::Detail::PanelColor) && HasColor(Theme::DimColor), "the plugin menu uses the overlay theme");
    Check(ImGui::GetColorU32(ImGuiCol_WindowBg) == IM_COL32_BLACK && ImGui::GetStyle().WindowRounding == 0, "the menu restores the caller's style");
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    const Manager& m = Manager_Update();
    Check(m.CanRead && m.Count == 5 && strcmp(m.Plugins[0].Name.name, "A") == 0 && strcasecmp(m.Plugins[1].Name.name, "b") == 0 && Find("new") != nullptr, "it lists each plugin once, and not what hen leaves out");
    Check(!Find("A")->StartsAtBoot && m.Plugins[1].StartsAtBoot, "it knows which ones start at boot");
    Check(m.Plugins[1].BootError == HenResult_Exited && Find("new")->BootError == HenResult_NoFile && Find("A")->BootError == 0 && Find("nx2-imgui")->BootError == 0, "and why one didn't");

    Press("A", "###run");
    Check(g_Hen.Asked == "A" && g_Hen.Action == HenActionType_Start && m.IsBusy, "a stopped one can be started");
    const int opened = g_Hen.OpenedSessions;
    Reopen();
    Check(m.IsBusy && g_Hen.OpenedSessions == opened && Find("nx2-imgui")->State == HenState_Running, "nothing is opened while it starts, or the menu could freeze");
    Press("new", "###run");
    Check(g_Hen.Asked.empty(), "only one at a time");
    g_Hen.Asked = "A";
    Finish(0, HenState_Running);
    Frames(10);
    Check(!m.IsBusy && m.ActionError == 0 && Find("A")->State == HenState_Running, "then it runs");
    Press("A", "Restart");
    Check(g_Hen.Asked == "A" && g_Hen.Action == HenActionType_Restart, "it can be restarted");
    g_Hen.States["A"] = HenState_Stopped;
    Frames(30);
    const HenState state = Find("A")->State;
    Reopen();
    Check(m.IsBusy && state == HenState_Running && Find("A")->State == HenState_Running, "its buttons don't change until that is done");
    Finish(HenResult_BadFile, HenState_Running);
    Frames(10);
    Check(!m.IsBusy && m.ActionError == HenResult_BadFile && Find("A")->State == HenState_Running, "an error is shown, and the old one still runs");
    Press("A", "###run");
    Check(g_Hen.Asked == "A" && g_Hen.Action == HenActionType_Stop, "it can be stopped");
    Finish(HenResult_StillRunning, HenState_Closing);
    Frames(10);
    Check(m.ActionError == HenResult_StillRunning, "it says when that takes longer");
    Press("A", "###run");
    Check(g_Hen.Asked == "A" && g_Hen.Action == HenActionType_ForceStop, "or ended if it doesn't close");
    Finish(HenResult_StillRunning, HenState_Closing);
    Frames(10);
    g_Hen.States["A"] = HenState_Stopped;
    Frames(30);
    Check(m.ActionError == 0, "the error is gone once it closed");
    g_Hen.States["A"] = HenState_Running;
    Frames(30);
    Press("A", "Restart");
    Finish(HenResult_Exited, HenState_Stopped);
    Frames(30);
    Check(m.ActionError == HenResult_Exited, "but not that a new version doesn't start");
    g_Hen.RunError = HenResult_Busy;
    Press("A", "###run");
    Check(!m.IsBusy && m.ActionError == HenResult_Busy, "it doesn't wait if hen refuses");
    g_Hen.RunError = 0;
    Reopen();
    Check(m.ActionError == 0, "the error is gone the next time");

    // the switch at the right end stays what it was
    for (const u64 button : { (u64)HidNpadButton_Down, (u64)HidNpadButton_Left, (u64)HidNpadButton_A })
        for (int i = 0; i < (button == HidNpadButton_A ? 1 : 3); i++)
        {
            Frame({ .Buttons = button });
            Frames(3);
        }
    Check(!g_Hen.Asked.empty() && m.IsBusy, "it works with a controller");
    Finish(0, HenState_Stopped);
    Frames(10);

    g_Hen.IsSlow = true;
    AddFolder("later");
    Reopen();
    Press("later", "###run");
    Check(!Find("later")->IsKnown && !m.IsBusy, "a plugin can't be started before hen said if it runs");
    Press("renamed", "###run");
    Check(Find("renamed")->IsSelf && !m.IsBusy, "and this plugin can't be stopped meanwhile");
    const bool at_boot = Find("new")->StartsAtBoot;
    Press("new", "##boot");
    const bool changed = Find("new")->StartsAtBoot != at_boot;
    Press("new", "##boot");
    Press("new", "###run");
    Check(changed && m.IsBusy && g_Hen.Asked.empty(), "the menu works while hen takes long to answer");
    Answer();
    Check(g_Hen.Asked == "new" && g_Hen.Action == HenActionType_Start, "then hen gets what was chosen, even if the menu is closed by now");
    g_Hen.IsSlow = false;
    Frames(10);
    Check(Find("later")->IsKnown && m.IsBusy, "and the menu gets the states with the next answer");
    Finish(0, HenState_Stopped);
    Frames(10);
    Check(!m.IsBusy, "and is asked until it's done");

    Press("nx2-imgui", "###run");
    Check(g_Hen.Asked.empty(), "the overlay can't be stopped");
    Press("renamed", "###run");
    Check(g_Hen.Asked.empty(), "or this plugin, whatever its name is");

    Press("A", "##boot");
    Check(Find("A")->StartsAtBoot && !Exists(FOLDER "/A/flags/manual.flag"), "it can be started at boot");
    Press("new", "##boot");
    Check(!Find("new")->StartsAtBoot && Exists(FOLDER "/new/flags/manual.flag"), "or not, also before hen made its folder");
    const bool was_listed = Find("copied") != nullptr;
    WriteFile(FOLDER "/copied.nso", "");
    Reopen();
    Check(!Find("new")->StartsAtBoot && Find("A")->StartsAtBoot, "that is kept");
    Check(!was_listed && Find("copied") != nullptr, "one that was copied meanwhile is listed, however soon the menu is reopened");
    remove(FOLDER "/copied.nso");
    g_Hen.CommitError = 1;
    Press("A", "##boot");
    Check(Find("A")->StartsAtBoot && m.CantSave, "it says when it can't be saved");
    g_Hen.CommitError = 0;
    Reopen();
    Check(!m.CantSave, "but not forever");

    const auto is_listed = [](const char* plugin) { Press(plugin, "###run"); return g_Hen.Asked == plugin; };
    mkdir(FOLDER "/removed", 0700);
    mkdir(FOLDER "/removed/flags", 0700);
    WriteFile(FOLDER "/removed/flags/manual.flag", "");
    g_Hen.States["removed"] = HenState_Running;
    Reopen();
    Check(is_listed("removed") && g_Hen.Action == HenActionType_Stop, "a removed plugin that still runs can be stopped");
    Finish(0, HenState_Stopped);
    Frames(10);
    const bool was_hidden = !is_listed("removed");
    Reopen();
    Check(was_hidden && !is_listed("removed"), "then its folder isn't listed anymore");
    WriteFile(FOLDER "/removed.nso", "");
    Reopen();
    Check(is_listed("removed") && g_Hen.Action == HenActionType_Start, "but it is if it's installed again");
    Finish(HenResult_BadFile, HenState_Stopped);
    Frames(10);
    remove(FOLDER "/removed.nso");
    WriteFile(FOLDER "/removed/wrong-name.nso", "");
    Reopen();
    Check(is_listed("removed"), "or if there's something else in its folder, so the menu can say what's wrong");
    Finish(HenResult_NoFile, HenState_Stopped);
    Frames(10);
    g_Hen.States.erase("removed");
    for (const char* path : { FOLDER "/removed/wrong-name.nso", FOLDER "/removed/flags/manual.flag", FOLDER "/removed/flags", FOLDER "/removed" })
        remove(path);
    Reopen();

    const auto is_failed = [&] { return !m.Plugins[1].WasRunning && m.Plugins[1].BootError != 0; };
    const bool was_failed = is_failed();
    g_Hen.States[m.Plugins[1].Name.name] = HenState_Running;
    Frames(30);
    g_Hen.States[m.Plugins[1].Name.name] = HenState_Stopped;
    Reopen();
    Check(was_failed && !is_failed(), "why it didn't start at boot is old news once it ran");

    // from the first plugin
    for (int i = 0; i < 3; i++)
        PressButton(HidNpadButton_Up);
    g_Hen.States["A"] = g_Hen.States[m.Plugins[1].Name.name] = HenState_Running;
    Frames(30);
    PressButton(HidNpadButton_Left);
    PressButton(HidNpadButton_Left);
    PressButton(HidNpadButton_A);
    PressButton(HidNpadButton_Down);
    const bool stays_in_column = m.IsBusy && HasFocus(m.Plugins[1].Name.name, "Restart");
    g_Hen.Asked.clear();
    PressButton(HidNpadButton_A);
    Check(stays_in_column && g_Hen.Asked.empty(), "while one restarts, a controller can go to the same button of the next one");
    PressButton(HidNpadButton_Up);
    g_Hen.Asked = "A";
    Finish(HenResult_BadFile, HenState_Stopped);
    Frames(30);
    Check(HasFocus("A", "###run"), "if it doesn't start again, the focus goes to its start button");
    PressButton(HidNpadButton_B);
    Check(HasFocus("A", "###run") && g_Backs == 1, "b leaves the menu, and doesn't take the focus away");
    Frame({ .Touching = true, .TouchX = 20, .TouchY = 20 });
    Frames(3);
    PressButton(HidNpadButton_Down);
    Check(HasFocus(m.Plugins[1].Name.name, "###run"), "a controller still works after a tap next to the menu");
    g_Hen.States.erase("A");
    g_Hen.States.erase(m.Plugins[1].Name.name);
    g_Hen.Asked.clear();

    // the first button at the right is the one of A
    static constexpr float boot = Width - BootWidth / 2, run = Width - BootWidth - Theme::Gap - ButtonWidth / 2;
    const InputState finger = { .Touching = true, .TouchX = GetList()->Pos.x + run, .TouchY = GetList()->Pos.y + 30 };
    g_Hen.States["A"] = HenState_Running;
    Frames(30);
    Frame(finger);
    g_Hen.States.erase("A");
    for (int i = 0; i < 30; i++)
        Frame(finger);
    Frames(3);
    Check(Find("A")->State == HenState_Stopped && g_Hen.Asked.empty(), "a finger that is on stop when the plugin has stopped doesn't start it");
    Frame(finger);
    Frames(3);
    Check(g_Hen.Asked == "A" && g_Hen.Action == HenActionType_Start, "the next tap does");
    Finish(0, HenState_Stopped);
    Frames(10);
    g_Hen.States.erase("A");
    g_Hen.Asked.clear();

    Check(!m.HasMore, "all of them fit");
    for (int i = 0; i < MaxListed; i++)
        AddFolder("many" + std::to_string(i));
    Reopen();
    Check(m.HasMore && m.Count == MaxListed, "it says when there are too many");

    const ImVec2 name(GetList()->Pos.x + 50, GetList()->Pos.y + 200);
    for (int i = 0; i <= 10; i++)
        Frame({ .Touching = true, .TouchX = name.x, .TouchY = name.y - i * 10 });
    Frame({});
    Check(GetList()->Scroll.y >= 80 && g_Hen.Asked.empty(), "the list can be dragged");
    // from the bottom of the button to its top, so the finger never leaves it
    const auto swipe = [&](float x)
    {
        ImGui::SetScrollY(GetList(), 0);
        Frames(2);
        for (int i = 0; i <= 10; i++)
            Frame({ .Touching = true, .TouchX = GetList()->Pos.x + x, .TouchY = GetList()->Pos.y + 3 * Theme::RowHeight + 45 - i * 3 });
        Frames(3);
        return GetList()->Scroll.y;
    };
    const auto starts = [&] { return std::count_if(m.Plugins, m.Plugins + m.Count, [](const ListedPlugin& plugin) { return plugin.StartsAtBoot; }); };
    const auto before = starts();
    const bool by_button = swipe(run) >= 15, by_switch = swipe(boot) >= 15;
    Check(by_button && by_switch, "also by the buttons and switches in its rows");
    Check(g_Hen.Asked.empty() && starts() == before, "and a short swipe on one doesn't press it");
    PressButton(HidNpadButton_Down); // only shows the highlight again
    PressButton(HidNpadButton_Down);
    for (int i = 0; i < MaxListed; i++)
    {
        const std::string many = "many" + std::to_string(i);
        remove((FOLDER "/" + many + "/" + many + ".nso").c_str());
        rmdir((FOLDER "/" + many).c_str());
    }
    const ImGuiID last = ImGui::GetCurrentContext()->NavId;
    Reopen();
    Frames(5);
    Check(last != 0 && HasFocus("A", "##boot") && GetList()->Scroll.y == 0, "if a plugin with the focus is gone, the first one gets it");
    const bool was_on = Find("A")->StartsAtBoot;
    PressButton(HidNpadButton_A);
    Check(!was_on && Find("A")->StartsAtBoot, "a controller can switch it");

    g_Hen.Error = HenResult_UnknownCommand;
    Reopen();
    Press("A", "###run");
    Check(m.Error == HenResult_UnknownCommand && g_Hen.Asked.empty(), "an old hen gets no commands");
    Check(g_Hen.OpenSessions == 0, "no session stays open");
    ImGui::DestroyContext();
    if (chdir("/") == 0 && system((std::string("rm -r ") + folder).c_str()) != 0)
        return 1;
    return CheckResult();
}
