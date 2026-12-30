#include "manager.h"
#include "clock.h"
#include "directory.h"
#include "link.h"
#include "nx2-imgui/overlay.h"
#include <algorithm>
#include <atomic>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define FOLDER "sdmc:/kaihen/plugins"

static constexpr u64 RefreshMs = 1000, BusyRefreshMs = 200;

static constexpr int    Priority = 0x2C; // the same as the menu
static constexpr size_t StackSize = 0x8000;

static Manager g_Manager;
static u64     g_RefreshAt;
static std::atomic<bool> g_ActionWaits; // for the work before it

enum WorkType
{
    Work_ReadStates,
    Work_StartAction,
    Work_CheckAction,
};

// hen can take half a second to answer, so it's asked in a thread. only that uses this until it's done
static struct
{
    Thread            Handle;
    bool              IsStarted;
    std::atomic<bool> IsDone;
    // open while hen is busy. opening another one then can take until the plugin has started, and longer if it never does
    Service           Hen;

    WorkType          Type;
    HenAction         Action;
    HenPluginName     Names[MaxListed];
    int               Count;

    Result            Error; // from Type
    HenActionStatus   Status;
    HenProcess        Processes[MaxListed];
    int               ReadCount;
    Result            ReadError;
} g_Work;

static void GetFlagPath(const char* name, char (&out)[128]) { snprintf(out, sizeof(out), FOLDER "/%s/flags/manual.flag", name); }

// hpak deletes a plugin's files, but can't delete its folder, or the flags that a menu like this one made
static bool IsRemoved(const char* name)
{
    char path[128];
    snprintf(path, sizeof(path), FOLDER "/%s", name);
    bool has_files = false;
    const int error = ListDirectory(path, [&](const dirent& entry)
    {
        has_files |= strcmp(entry.d_name, ".") != 0 && strcmp(entry.d_name, "..") != 0 && strcasecmp(entry.d_name, "flags") != 0;
    });
    // a new version can be next to the folder
    snprintf(path, sizeof(path), FOLDER "/%s.nso", name);
    return error == 0 && !has_files && access(path, F_OK) != 0;
}

static void AddPlugin(const char* name, size_t length)
{
    Manager& m = g_Manager;
    // hen leaves these out too
    if (length == 0 || length >= sizeof(HenPluginName::name) || name[0] == '.' || strcasecmp(name, "__MACOSX") == 0)
        return;
    ListedPlugin plugin = {};
    memcpy(plugin.Name.name, name, length);
    if (strcasecmp(plugin.Name.name, "layeredfs") == 0)
        return;
    // a new version can be next to the folder of the old one
    for (int i = 0; i < m.Count; i++)
        if (strcasecmp(m.Plugins[i].Name.name, plugin.Name.name) == 0)
            return;
    m.HasMore |= m.Count == MaxListed;
    if (m.Count == MaxListed)
        return;
    char flag[128];
    GetFlagPath(plugin.Name.name, flag);
    plugin.StartsAtBoot = access(flag, F_OK) != 0;
    plugin.IsRemoved = IsRemoved(plugin.Name.name);
    m.Plugins[m.Count++] = plugin;
}

// hen has a result for most of them, but not for wrong files
static Result ParseBootError(const char* text)
{
    // not an error if it was turned off
    if ((strncmp(text, "not started", 11) != 0 && strncmp(text, "failed", 6) != 0) || strstr(text, "manual.flag") != nullptr)
        return 0;
    unsigned rc;
    if (const char* result = strstr(text, "result 0x"); result != nullptr && sscanf(result, "result 0x%x", &rc) == 1)
        return rc;
    return strstr(text, ": no ") != nullptr ? HenResult_NoFile : HenResult_BadFile;
}

// hen writes a line for each plugin once the console has started
static void ReadBootErrors()
{
    FILE* f = fopen("sdmc:/kaihen/plugin-status.txt", "r");
    if (f == nullptr)
        return;
    char line[256];
    while (fgets(line, sizeof(line), f) != nullptr)
    {
        char* text = strstr(line, ": ");
        if (text == nullptr)
            continue;
        *text = 0;
        for (int i = 0; i < g_Manager.Count; i++)
            if (strcasecmp(g_Manager.Plugins[i].Name.name, line) == 0)
                g_Manager.Plugins[i].BootError = ParseBootError(text + 2);
    }
    fclose(f);
}

static void ReadFolder()
{
    static Manager old;
    Manager& m = g_Manager;
    old = m;
    m.Count = 0;
    m.HasMore = false;
    m.CanRead = Overlay_OpenSdCard();
    if (!m.CanRead)
        return;
    const int error = ListDirectory(FOLDER, [](const dirent& entry)
    {
        const char* name = entry.d_name;
        const size_t length = strlen(name);
        if (entry.d_type == DT_DIR)
            AddPlugin(name, length);
        // hen moves it into a folder when it starts it
        else if (length > 4 && strcasecmp(name + length - 4, ".nso") == 0)
            AddPlugin(name, length - 4);
    });
    if (error)
    {
        Overlay_Log("can't list " FOLDER ": errno %d", error);
        m.CanRead = false;
        m.Count = 0;
        return;
    }
    std::sort(m.Plugins, m.Plugins + m.Count, [](const ListedPlugin& a, const ListedPlugin& b) { return strcasecmp(a.Name.name, b.Name.name) < 0; });
    ReadBootErrors();
    for (int i = 0; i < m.Count; i++)
        for (int k = 0; k < old.Count; k++)
            if (strcmp(m.Plugins[i].Name.name, old.Plugins[k].Name.name) == 0)
            {
                m.Plugins[i].IsKnown = old.Plugins[k].IsKnown;
                m.Plugins[i].IsSelf = old.Plugins[k].IsSelf;
                m.Plugins[i].State = old.Plugins[k].State;
                m.Plugins[i].WasRunning = old.Plugins[k].WasRunning;
            }
}

// ---- in the thread

static void ReadStates()
{
    auto& w = g_Work;
    w.ReadError = 0;
    for (w.ReadCount = 0; w.ReadCount < w.Count; w.ReadCount++)
    {
        w.ReadError = serviceDispatchInOut(&w.Hen, HenCommand_GetProcess, w.Names[w.ReadCount], w.Processes[w.ReadCount]);
        if (R_FAILED(w.ReadError))
            return;
    }
}

static void Work()
{
    auto& w = g_Work;
    w.Error = w.Type == Work_CheckAction ? 0 : Link_OpenHen(&w.Hen);
    if (R_SUCCEEDED(w.Error))
    {
        bool keep = false;
        switch (w.Type)
        {
        case Work_StartAction:
            w.Error = serviceDispatchIn(&w.Hen, HenCommand_RunAction, w.Action);
            keep = R_SUCCEEDED(w.Error);
            break;
        case Work_CheckAction:
            w.Error = serviceDispatchOut(&w.Hen, HenCommand_GetActionStatus, w.Status);
            keep = R_SUCCEEDED(w.Error) && w.Status.Phase != HenActionPhase_Finished;
            ReadStates();
            break;
        case Work_ReadStates:
            ReadStates();
            break;
        }
        if (!keep)
            serviceClose(&w.Hen);
    }
}

static void PrepareAction()
{
    g_Work.Type = Work_StartAction;
    g_Work.Action = { g_Manager.ActionName, g_Manager.Action, 0 };
}

static void RunWork(void*)
{
    Work();
    // chosen meanwhile. if the menu is closed already, it would only start the next time
    if (g_ActionWaits.exchange(false))
    {
        PrepareAction();
        Work();
    }
    g_Work.IsDone = true;
}

// ---- in the menu

static void UseStates()
{
    Manager& m = g_Manager;
    const auto& w = g_Work;
    u64 own_id = 0;
    (void)svcGetProcessId(&own_id, CUR_PROCESS_HANDLE);
    m.Error = w.ReadError;
    for (int i = 0; i < w.ReadCount; i++)
    {
        // the folder can have changed since
        ListedPlugin* plugin = std::find_if(m.Plugins, m.Plugins + m.Count, [&](const ListedPlugin& p) { return strcmp(p.Name.name, w.Names[i].name) == 0; });
        const bool is_last = strcmp(w.Names[i].name, m.ActionName.name) == 0;
        // it would look stopped for a moment while it restarts
        if (plugin == m.Plugins + m.Count || (is_last && m.IsBusy))
            continue;
        const HenProcess& process = w.Processes[i];
        if (process.State != plugin->State && is_last)
            m.ActionError = 0;
        plugin->IsKnown = true;
        plugin->State = process.State;
        plugin->IsSelf = process.Id != 0 && process.Id == own_id;
        plugin->WasRunning |= process.State != HenState_Stopped;
    }
}

static void UseWork()
{
    Manager& m = g_Manager;
    const auto& w = g_Work;
    switch (w.Type)
    {
    case Work_ReadStates:
        if (R_SUCCEEDED(w.Error))
            UseStates();
        else
            m.Error = w.Error;
        break;
    case Work_StartAction:
        m.IsBusy = R_SUCCEEDED(w.Error);
        m.ActionError = w.Error;
        if (!m.IsBusy)
            Overlay_Log("can't ask for action %u for %s: 0x%x", m.Action, m.ActionName.name, m.ActionError);
        break;
    case Work_CheckAction:
        m.IsBusy = R_SUCCEEDED(w.Error) && w.Status.Phase != HenActionPhase_Finished;
        UseStates();
        if (m.IsBusy)
            break;
        // after the states, or their change would clear it
        m.ActionError = R_FAILED(w.Error) ? w.Error : w.Status.Error;
        if (R_FAILED(m.ActionError))
            Overlay_Log("action %u failed for %s: 0x%x, stage %u", m.Action, m.ActionName.name, m.ActionError, w.Status.Stage);
        break;
    }
    g_RefreshAt = NowMs() + (m.IsBusy ? BusyRefreshMs : RefreshMs);
}

static void StartWork()
{
    Manager& m = g_Manager;
    auto& w = g_Work;
    w.Type = m.IsBusy ? Work_CheckAction : Work_ReadStates;
    if (g_ActionWaits.exchange(false))
        PrepareAction();
    w.Count = m.Count;
    for (int i = 0; i < m.Count; i++)
        w.Names[i] = m.Plugins[i].Name;
    w.IsDone = false;
    w.Status = {};
    w.ReadCount = 0;
    Result rc = threadCreate(&w.Handle, RunWork, nullptr, nullptr, StackSize, Priority, -2);
    if (R_SUCCEEDED(rc))
    {
        rc = threadStart(&w.Handle);
        if (R_FAILED(rc))
            threadClose(&w.Handle);
    }
    w.IsStarted = R_SUCCEEDED(rc);
    if (w.IsStarted)
        return;
    // the action goes on without us, so ask again later
    if (w.Type == Work_CheckAction)
    {
        g_RefreshAt = NowMs() + RefreshMs;
        return;
    }
    w.Error = rc;
    UseWork();
}

void Manager_Open()
{
    ReadFolder();
    g_Manager.ActionError = 0;
    g_Manager.CantSave = false;
    g_RefreshAt = 0;
}

Manager& Manager_Update()
{
    auto& w = g_Work;
    if (w.IsStarted && w.IsDone)
    {
        threadWaitForExit(&w.Handle);
        threadClose(&w.Handle);
        w.IsStarted = false;
        UseWork();
    }
    if (!w.IsStarted && (g_ActionWaits || NowMs() >= g_RefreshAt))
        StartWork();
    return g_Manager;
}

void Manager_Run(const HenPluginName& name, HenActionType action)
{
    Manager& m = g_Manager;
    m.ActionName = name;
    m.Action = action;
    m.ActionError = 0;
    m.IsBusy = true;
    g_ActionWaits = true; // last, the thread can take it from here
}

void Manager_SetStartsAtBoot(ListedPlugin& plugin, bool starts)
{
    char path[128];
    GetFlagPath(plugin.Name.name, path);
    bool ok;
    if (starts)
        ok = remove(path) == 0 || errno == ENOENT;
    else
    {
        // if this fails, opening the file does too
        char folder[128];
        snprintf(folder, sizeof(folder), FOLDER "/%s", plugin.Name.name);
        mkdir(folder, 0777);
        snprintf(folder, sizeof(folder), FOLDER "/%s/flags", plugin.Name.name);
        mkdir(folder, 0777);
        FILE* f = fopen(path, "w");
        ok = f != nullptr && fclose(f) == 0;
    }
    Result commit = 0;
    ok = ok && R_SUCCEEDED(commit = fsdevCommitDevice("sdmc"));
    if (ok)
        plugin.StartsAtBoot = starts;
    else
        Overlay_Log("can't change %s: 0x%x", path, R_FAILED(commit) ? commit : fsdevGetLastResult());
    g_Manager.CantSave = !ok;
}
