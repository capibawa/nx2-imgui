// an ftp server for the sd card, and its menu

#include "clock.h"
#include "log.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include "settings.h"
#include <algorithm>
#include <dirent.h>
#include <stdio.h>
#include <strings.h>
#include <utility>

// at most. the server needs 2 MB for the network, 1 MB for its threads and up to 7 MB for transfers. the menu gets the rest
extern "C" { size_t __nx_heap_size = 0xE00000; }

static constexpr char  OwnName[] = "nx2-imgui-ftp";
static const std::string AddressStart = "ftp://";
static constexpr float Width = 560, ControlWidth = 280, ButtonWidth = 128, PageButtonWidth = 104, NewWidth = 64;
static constexpr float NameX = 28, ShownRows = 7.5f; // half of one shows that there are more
static constexpr int   PasswordLength = 8;
static constexpr u64   SaveDelayMs = 500;

struct StateText
{
    ImU32       Color;
    std::string Name, Text;
};

enum Page
{
    Page_Main,
    Page_Clients,
    Page_Folders,
};

static Settings g_Settings, g_Saved;
static bool     g_IsOn, g_CanSave, g_HasSaveFailed;
static Page     g_Page, g_LastPage;
static bool     g_IsNewPage; // or another folder

static struct
{
    std::string              Path, LastPath;
    std::vector<std::string> Names; // of the folders in it
    bool                     CanRead;
} g_Browser;

// ---- settings

// digits are the quickest to type
static std::string MakePassword()
{
    std::string password;
    while (password.size() < PasswordLength)
    {
        u8 value;
        randomGet(&value, sizeof(value));
        if (value < 250) // or some digits would come more often
            password += '0' + value % 10;
    }
    return password;
}

// also turns the server on if it should start with the console
static void LoadSettings()
{
    static Mutex lock;
    static bool loaded;
    mutexLock(&lock);
    if (!loaded)
    {
        loaded = true;
        char text[2048];
        g_CanSave = Overlay_LoadSettings(text, sizeof(text));
        g_Settings = g_Saved = Settings_Parse(text);
        if (g_Settings.Server.Password.empty())
            g_Settings.Server.Password = MakePassword();
        g_IsOn = g_Settings.StartsAtBoot;
        Server_Set(g_Settings.Server, g_IsOn);
    }
    mutexUnlock(&lock);
}

static void SaveSettings()
{
    static Settings last;
    static u64 changed_at;
    const u64 now = NowMs();
    if (!(g_Settings == last))
        changed_at = now;
    last = g_Settings;
    // not while a slider moves. with a controller it can stay active until the menu closes
    if (!g_CanSave || g_Settings == g_Saved || (ImGui::IsAnyItemActive() && now < changed_at + SaveDelayMs))
        return;
    // the sd card can be full now, but not at the next change
    g_HasSaveFailed = !Overlay_SaveSettings(Settings_Format(g_Settings).c_str());
    g_Saved = g_Settings;
}

static void StartAtBoot(void*)
{
    svcSleepThread(LogSafeNs);
    LoadSettings();
}

// ---- texts

// a long name is cut off at the end, so it comes last
static std::string GetClientText(const ServerClient& client)
{
    if (client.File.empty())
        return "Connected";
    const std::string done = client.Size != 0 ? std::to_string(client.Moved * 100 / client.Size) + '%' : GetSizeText(client.Moved);
    return (client.IsUpload ? "Receiving " : "Sending ") + done + ", " + GetSizeText(client.Speed) + "/s: " + client.File.substr(client.File.rfind('/') + 1);
}

static StateText GetErrorText(const ServerStatus& status)
{
    char text[96];
    snprintf(text, sizeof(text), "Error 0x%x, see /logs/%s.log", status.Code, OwnName);
    switch (status.Error)
    {
    case ServerError_SdCard:   return { ErrorColor, "Can't open the SD card", text };
    case ServerError_Port:     return { ErrorColor, "Can't use port " + std::to_string(g_Settings.Server.Port), "Choose another one" };
    case ServerError_NoFolder: return { ErrorColor, "Can't open the folder", "It's gone, choose another one" };
    default:                   return { ErrorColor, "Can't use the network", text };
    }
}

static StateText GetStateText(const ServerStatus& status)
{
    if (status.State == ServerState_Off)
        return { DimColor, "Off", "Turn it on to open the SD card on a PC" };
    if (status.Error != ServerError_None)
        return GetErrorText(status);
    if (status.State == ServerState_Starting)
        return { BusyColor, "Starting...", "" };
    if (status.Address.empty())
        return { BusyColor, "No network", "Connect the console to your network" };
    const std::string address = AddressStart + status.Address + ':' + std::to_string(g_Settings.Server.Port);
    const auto is_moving = [](const ServerClient& client) { return !client.File.empty(); };
    const int count = std::count_if(status.Clients.begin(), status.Clients.end(), is_moving);
    if (count == 0)
        return { GoodColor, address, "On" };
    if (count == 1)
        return { GoodColor, address, GetClientText(*std::find_if(status.Clients.begin(), status.Clients.end(), is_moving)) };
    u64 speed = 0;
    for (const ServerClient& client : status.Clients)
        speed += is_moving(client) ? client.Speed : 0;
    return { GoodColor, address, GetSizeText(speed) + "/s, " + std::to_string(count) + " files" };
}

// ---- the main page

static void DrawSwitch(const char* name, const char* id, bool* value)
{
    if (BeginSetting(name, Width, ControlHeight))
        *value = !*value;
    ThemeCheckbox(id, value);
    EndSetting(Width);
}

static void DrawSlider(const char* name, const char* id, int* value, int min, int max, const char* format)
{
    BeginSetting(name, Width, ControlWidth);
    ImGui::SliderInt(id, value, min, max, format, ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
    EndSetting(Width);
}

// an empty text is refused
static void DrawText(const char* id, std::string* value)
{
    char text[MaxLoginLength + 1];
    snprintf(text, sizeof(text), "%s", value->c_str());
    if (ImGui::InputText(id, text, sizeof(text), ImGuiInputTextFlags_EnterReturnsTrue) && text[0] != 0)
        *value = text;
}

static void DrawPort(int* value)
{
    // the server only gets it once the button is released
    static int port;
    static bool is_active;
    if (!is_active)
        port = *value;
    BeginSetting("Port", Width, ControlWidth);
    ImGui::InputInt("##Port", &port, 1, 100, ImGuiInputTextFlags_CharsDecimal);
    is_active = ImGui::IsItemActive();
    if (!is_active && port >= 1 && port <= MaxPort)
        *value = port;
    EndSetting(Width);
}

static void Browse(const std::string& path)
{
    g_Browser = { path, g_Browser.Path, {}, false };
    DIR* folder = Overlay_OpenSdCard() ? opendir(("sdmc:" + path).c_str()) : nullptr;
    if (folder == nullptr)
        return;
    g_Browser.CanRead = true;
    while (const dirent* entry = readdir(folder))
        if (entry->d_type == DT_DIR && strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0)
            g_Browser.Names.push_back(entry->d_name);
    closedir(folder);
    std::sort(g_Browser.Names.begin(), g_Browser.Names.end(), [](const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
}

// the end of a path says the most
static std::string ShortenPath(const std::string& path, float width)
{
    std::string text = path;
    for (size_t start = 1; ImGui::CalcTextSize(text.c_str(), text.c_str() + text.size()).x > width; start++)
    {
        // not in the middle of a letter
        while ((path[start] & 0xC0) == 0x80)
            start++;
        text = "..." + path.substr(start);
    }
    return text;
}

static void DrawFolder(const std::string& folder)
{
    BeginSetting("Folder", Width, ControlWidth);
    const ImVec2 pos = ImGui::GetCursorScreenPos(), space = ImGui::GetStyle().FramePadding;
    if (ImGui::Button("##folder", ImVec2(ControlWidth, ControlHeight)))
    {
        g_Page = Page_Folders;
        Browse(folder);
        if (!g_Browser.CanRead)
            Browse("/");
    }
    if (g_IsNewPage && g_LastPage == Page_Folders)
        ImGui::FocusItem();
    // a label would be in the middle, and end at a ##
    const std::string text = ShortenPath(folder, ControlWidth - 2 * space.x);
    ImGui::GetWindowDrawList()->AddText(ImVec2(pos.x + space.x, pos.y + space.y), ImGui::GetColorU32(ImGuiCol_Text), text.c_str(), text.c_str() + text.size());
    EndSetting(Width);
}

static void DrawState(const StateText& state)
{
    const ImVec2 start = ImGui::GetCursorPos(), screen = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(screen.x + 8, screen.y + RowHeight / 2), 6, state.Color);
    DrawRowText(screen, 0, NameX, Width - ButtonWidth - Gap, state.Color, state.Name.c_str(), state.Text.c_str());
    ImGui::SetCursorPos(ImVec2(start.x + Width - ButtonWidth, start.y + (RowHeight - ControlHeight) / 2));
    const ImVec2 size(ButtonWidth, ControlHeight);
    if (g_IsOn ? ImGui::Button("Turn off###on", size) : MainButton("Turn on###on", size))
        g_IsOn = !g_IsOn;
    EndRow(start);
    DrawLine(ImVec2(screen.x, screen.y + RowHeight - 2 * GetPixelSize()), Width);
}

static void DrawMain(const ServerStatus& status)
{
    ServerSettings& s = g_Settings.Server;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - (RowHeight - ControlHeight) / 2);
    DrawState(GetStateText(status));
    DrawSwitch("Turn on with the console", "##boot", &g_Settings.StartsAtBoot);
    DrawPort(&s.Port);
    DrawSwitch("Ask for a login", "##login", &s.NeedsLogin);
    ImGui::BeginDisabled(!s.NeedsLogin);
    BeginSetting("User name", Width, ControlWidth);
    DrawText("##User name", &s.User);
    EndSetting(Width);
    BeginSetting("Password", Width, ControlWidth);
    ImGui::SetNextItemWidth(ControlWidth - NewWidth - Gap);
    DrawText("##Password", &s.Password);
    ImGui::SameLine(0, Gap);
    if (ImGui::Button("New", ImVec2(NewWidth, ControlHeight)))
        s.Password = MakePassword();
    EndSetting(Width);
    ImGui::EndDisabled();
    DrawFolder(s.Folder);
    DrawSwitch("Read-only", "##readonly", &s.IsReadOnly);
    DrawSlider("Disconnect when idle", "##idle", &s.IdleMinutes, 0, MaxIdleMinutes, s.IdleMinutes == 0 ? "Never" : "%d min");
    const int count = status.Clients.size();
    char label[48];
    snprintf(label, sizeof(label), count == 1 ? "%d connection###clients" : "%d connections###clients", count);
    ImGui::BeginDisabled(count == 0);
    if (ImGui::Button(count == 0 ? "No connections###clients" : label, ImVec2(Width, ControlHeight)))
        g_Page = Page_Clients;
    if (g_IsNewPage && g_LastPage == Page_Clients && count != 0)
        ImGui::FocusItem();
    ImGui::EndDisabled();
}

// ---- the other pages

static void DrawClient(const ServerClient& client)
{
    ImGui::PushID(client.Id);
    const ImVec2 start = ImGui::GetCursorPos();
    const float end = Width - ButtonWidth - Gap;
    DrawRowText(ImGui::GetCursorScreenPos(), Width, 0, end, client.File.empty() ? DimColor : GoodColor, client.Address.c_str(), GetClientText(client).c_str());
    DragArea(end);
    ImGui::SetCursorPos(ImVec2(start.x + Width - ButtonWidth, start.y + (RowHeight - ControlHeight) / 2));
    if (ImGui::Button("Disconnect", ImVec2(ButtonWidth, ControlHeight)))
        Server_Disconnect(client.Id);
    EndRow(start);
    ImGui::PopID();
}

template<typename F> static void DrawList(const char* id, int count, F&& draw_row)
{
    if (g_IsNewPage)
        ImGui::SetNextWindowScroll(ImVec2(0, 0));
    BeginList(id, Width + GetScrollbarSpace(count, ShownRows), count, ShownRows);
    for (int i = 0; i < count; i++)
        draw_row(i);
    EndList();
}

static void DrawClients(const ServerStatus& status)
{
    const StateText state = GetStateText(status);
    const bool goes_back = DrawPage(Width, PageButtonWidth, state.Color, state.Name.c_str(), state.Text.c_str(), "Back", [&]
    {
        if (status.Clients.empty())
        {
            // as high as one row, or the window would get smaller with the last one
            const ImVec2 start = ImGui::GetCursorPos();
            DrawLine(ImGui::GetCursorScreenPos(), Width);
            ImGui::SetCursorPosY(start.y + (RowHeight - ImGui::GetFontSize()) / 2);
            ImGui::TextDisabled("No connections");
            ImGui::SetCursorPos(ImVec2(start.x, start.y + (RowHeight + ControlHeight) / 2));
            ImGui::Dummy(ImVec2(0, 0));
        }
        else
            DrawList("clients", status.Clients.size(), [&](int i) { DrawClient(status.Clients[i]); });
    });
    if (goes_back)
        g_Page = Page_Main;
}

static bool DrawFolderRow(const char* name, bool gets_focus)
{
    ImGui::PushID(name, name + strlen(name)); // all of it, also with ### in it
    const ImVec2 start = ImGui::GetCursorPos(), screen = ImGui::GetCursorScreenPos();
    const bool pressed = RowButton(ImVec2(Width, RowHeight), true);
    if (gets_focus)
        ImGui::FocusItem();
    DragList();
    DrawLine(screen, Width);
    const ImVec2 pos(screen.x + Gap, screen.y + (RowHeight - ImGui::GetFontSize()) / 2), end(screen.x + Width - Gap, screen.y + RowHeight);
    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, end, end.x, name, name + strlen(name), nullptr);
    EndRow(start);
    ImGui::PopID();
    return pressed;
}

static void DrawFolders()
{
    const auto& b = g_Browser;
    std::string next;
    const auto draw = [&]
    {
        const bool has_parent = b.Path != "/";
        const int count = b.Names.size() + has_parent;
        if (count != 0)
            DrawList("folders", count, [&](int i)
            {
                const bool is_parent = has_parent && i == 0;
                const std::string name = is_parent ? ".." : b.Names[i - has_parent];
                const std::string path = is_parent ? b.Path.substr(0, std::max<size_t>(b.Path.rfind('/'), 1)) : (has_parent ? b.Path : "") + '/' + name;
                if (DrawFolderRow(name.c_str(), g_IsNewPage && g_LastPage == Page_Folders && path == b.LastPath))
                    next = path;
            });
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Gap);
        ImGui::BeginDisabled(!b.CanRead);
        if (MainButton("Use this folder", ImVec2(Width, ControlHeight)))
        {
            g_Settings.Server.Folder = b.Path;
            g_Page = Page_Main;
        }
        ImGui::EndDisabled();
    };
    const char* text = b.CanRead ? "FTP programs can only open what's in this folder" : "Can't open this folder";
    if (DrawPage(Width, PageButtonWidth, b.CanRead ? DimColor : ErrorColor, ShortenPath(b.Path, Width - PageButtonWidth - Gap).c_str(), text, "Back", draw))
        g_Page = Page_Main;
    if (!next.empty())
        Browse(next);
}

// ---- the menu

// or it would stay at a button that is gone. what was pressed to leave a page gets it back
static void ResetFocus()
{
    static std::pair<Page, std::string> last;
    const std::pair now(g_Page, g_Browser.Path);
    g_LastPage = last.first;
    g_IsNewPage = last != now;
    if (!g_IsNewPage)
        return;
    last = now;
    ImGui::FocusWindow(ImGui::GetCurrentWindow());
    ImGui::NavInitWindow(ImGui::GetCurrentWindow(), true);
}

static void DrawMenu()
{
    LoadSettings();
    const ServerStatus status = Server_GetStatus();
    const std::pair old(g_Settings.Server, g_IsOn);
    PushTheme();
    // in the middle, but on whole pixels even if a list makes it wider
    ImGui::SetNextWindowPos(ImVec2(640 - Width / 2 - ImGui::GetStyle().WindowPadding.x, 40));
    ImGui::SetNextWindowSizeConstraints(ImVec2(Width + 2 * ImGui::GetStyle().WindowPadding.x, 0), ImVec2(FLT_MAX, FLT_MAX));
    if (BeginWindow("FTP server", ImGuiWindowFlags_NoMove))
    {
        ResetFocus();
        switch (g_Page)
        {
        case Page_Main:    DrawMain(status); break;
        case Page_Clients: DrawClients(status); break;
        case Page_Folders: DrawFolders(); break;
        }
        SaveSettings();
        if (!g_CanSave)
            ImGui::TextColored(ImColor(ErrorColor), "Can't read the settings, so changes aren't saved");
        else if (g_HasSaveFailed)
            ImGui::TextColored(ImColor(ErrorColor), "Can't save that, see /logs/%s.log", OwnName);
    }
    ImGui::End();
    PopTheme();
    if (old != std::pair(g_Settings.Server, g_IsOn))
        Server_Set(g_Settings.Server, g_IsOn);
}

static const char* Describe()
{
    LoadSettings();
    static std::string text;
    text = GetStateText(Server_GetStatus()).Name;
    // there isn't much space
    if (text.starts_with(AddressStart))
        text.erase(0, AddressStart.size());
    return text.c_str();
}

int main()
{
    Result rc = Server_Start();
    static Thread boot_thread;
    if (R_SUCCEEDED(rc))
        rc = threadCreate(&boot_thread, StartAtBoot, nullptr, nullptr, 0x8000, 0x2C, -2);
    if (R_SUCCEEDED(rc))
        rc = threadStart(&boot_thread);
    if (R_FAILED(rc))
        return rc;
    OverlayInfo info = {};
    info.Name = OwnName;
    info.Title = "FTP server";
    info.Version = APP_VERSION;
    info.Author = "capibawa";
    info.Repository = "github.com/capibawa/nx2-imgui";
    info.OnDrawMenu = DrawMenu;
    info.OnDescribe = Describe;
    info.OnStop = Server_Stop;
    return Overlay_Run(info);
}
