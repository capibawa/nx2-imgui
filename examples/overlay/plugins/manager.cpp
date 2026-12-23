#include "manager.h"
#include "link.h"
#include "overlay.h"
#include <algorithm>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define FOLDER "sdmc:/kaihen/plugins"

static constexpr u64 RefreshMs = 1000, BusyRefreshMs = 200;
static constexpr u64 ReopenedMs = 1000; // without a call, the menu was closed

static Manager g_Manager;
static u64     g_CalledAt, g_RefreshAt;
// open while hen is busy. opening another one then can take until the plugin has started, and longer if it never does
static Service g_Hen;

static u64 NowMs() { return armTicksToNs(armGetSystemTick()) / 1000000; }

static void GetFlagPath(const char* name, char (&out)[128]) { snprintf(out, sizeof(out), FOLDER "/%s/flags/manual.flag", name); }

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
    DIR* folder = Overlay_OpenSdCard() ? opendir(FOLDER) : nullptr;
    m.CanRead = folder != nullptr;
    if (folder == nullptr)
        return;
    while (const dirent* entry = readdir(folder))
    {
        const char* name = entry->d_name;
        const size_t length = strlen(name);
        if (entry->d_type == DT_DIR)
            AddPlugin(name, length);
        // hen moves it into a folder when it starts it
        else if (length > 4 && strcasecmp(name + length - 4, ".nso") == 0)
            AddPlugin(name, length - 4);
    }
    closedir(folder);
    std::sort(m.Plugins, m.Plugins + m.Count, [](const ListedPlugin& a, const ListedPlugin& b) { return strcasecmp(a.Name.name, b.Name.name) < 0; });
    ReadBootErrors();
    for (int i = 0; i < m.Count; i++)
        for (int k = 0; k < old.Count; k++)
            if (strcmp(m.Plugins[i].Name.name, old.Plugins[k].Name.name) == 0)
            {
                m.Plugins[i].State = old.Plugins[k].State;
                m.Plugins[i].WasRunning = old.Plugins[k].WasRunning;
            }
}

static void ReadStates()
{
    Manager& m = g_Manager;
    u64 own_id = 0;
    (void)svcGetProcessId(&own_id, CUR_PROCESS_HANDLE);
    m.Error = 0;
    for (int i = 0; i < m.Count && R_SUCCEEDED(m.Error); i++)
    {
        ListedPlugin& plugin = m.Plugins[i];
        const bool is_last = strcmp(plugin.Name.name, m.ActionName.name) == 0;
        // it would look stopped for a moment while it restarts
        if (is_last && m.IsBusy)
            continue;
        HenProcess process = {};
        m.Error = serviceDispatchInOut(&g_Hen, HenCommand_GetProcess, plugin.Name, process);
        if (process.State != plugin.State && is_last)
            m.ActionError = 0;
        plugin.State = process.State;
        plugin.IsSelf = process.Id != 0 && process.Id == own_id;
        plugin.WasRunning |= process.State != HenState_Stopped;
    }
}

static void Refresh()
{
    Manager& m = g_Manager;
    if (!m.IsBusy)
    {
        m.Error = Link_OpenHen(&g_Hen);
        if (R_FAILED(m.Error))
            return;
        ReadStates();
        serviceClose(&g_Hen);
        return;
    }
    HenActionStatus status = {};
    Result rc = serviceDispatchOut(&g_Hen, HenCommand_GetActionStatus, status);
    m.IsBusy = R_SUCCEEDED(rc) && status.Phase != HenActionPhase_Finished;
    ReadStates();
    if (m.IsBusy)
        return;
    serviceClose(&g_Hen);
    // after the states, or their change would clear it
    m.ActionError = R_FAILED(rc) ? rc : status.Error;
    if (R_FAILED(m.ActionError))
        Overlay_Log("action %u failed for %s: 0x%x, stage %u", m.Action, m.ActionName.name, m.ActionError, status.Stage);
}

Manager& Manager_Update()
{
    Manager& m = g_Manager;
    const u64 now = NowMs();
    if (g_CalledAt == 0 || now > g_CalledAt + ReopenedMs)
    {
        ReadFolder();
        m.ActionError = 0;
        m.CantSave = false;
        g_RefreshAt = now;
    }
    if (now >= g_RefreshAt)
    {
        Refresh();
        g_RefreshAt = NowMs() + (m.IsBusy ? BusyRefreshMs : RefreshMs);
    }
    // hen can take a moment to answer
    g_CalledAt = NowMs();
    return m;
}

void Manager_Run(const HenPluginName& name, HenActionType action)
{
    Manager& m = g_Manager;
    m.ActionName = name;
    m.Action = action;
    m.ActionError = Link_OpenHen(&g_Hen);
    if (R_SUCCEEDED(m.ActionError))
    {
        const HenAction in = { name, action, 0 };
        m.ActionError = serviceDispatchIn(&g_Hen, HenCommand_RunAction, in);
        if (R_FAILED(m.ActionError))
            serviceClose(&g_Hen);
    }
    m.IsBusy = R_SUCCEEDED(m.ActionError);
    if (!m.IsBusy)
        Overlay_Log("can't ask for action %u for %s: 0x%x", action, name.name, m.ActionError);
    g_RefreshAt = g_CalledAt = NowMs();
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
