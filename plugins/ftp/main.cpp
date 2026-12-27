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
static constexpr float Width = 560, FieldWidth = 280, ButtonWidth = 128, PageButtonWidth = 104, NewWidth = 64;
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
static bool     g_HasBadPort; // was typed, until something else is pressed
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
    const std::string done = client.Size != 0 ? std::to_string(client.Moved * 100 / client.Size) + '%' : Theme::GetSizeText(client.Moved);
    return (client.IsUpload ? "Receiving " : "Sending ") + done + ", " + Theme::GetSizeText(client.Speed) + "/s: " + client.File.substr(client.File.rfind('/') + 1);
}

static StateText GetErrorText(const ServerStatus& status)
{
    char text[96];
    snprintf(text, sizeof(text), "Error 0x%x, see /logs/%s.log", status.Code, OwnName);
    switch (status.Error)
    {
    case ServerError_SdCard:   return { Theme::ErrorColor, "Can't open the SD card", text };
    case ServerError_Port:     return { Theme::ErrorColor, "Can't use port " + std::to_string(g_Settings.Server.Port), "Choose another one" };
    case ServerError_NoFolder: return { Theme::ErrorColor, "Can't open the folder", "It's gone, choose another one" };
    default:                   return { Theme::ErrorColor, "Can't use the network", text };
    }
}

static StateText GetStateText(const ServerStatus& status)
{
    if (status.State == ServerState_Off)
        return { Theme::DimColor, "Off", "Turn it on to open the SD card on a PC" };
    if (status.Error != ServerError_None)
        return GetErrorText(status);
    if (status.State == ServerState_Starting)
        return { Theme::BusyColor, "Starting...", "" };
    if (status.Address.empty())
        return { Theme::BusyColor, "No network", "Connect the console to your network" };
    const std::string address = AddressStart + status.Address + ':' + std::to_string(g_Settings.Server.Port);
    const auto is_moving = [](const ServerClient& client) { return !client.File.empty(); };
    const int count = std::count_if(status.Clients.begin(), status.Clients.end(), is_moving);
    if (count == 0)
        return { Theme::GoodColor, address, "On" };
    if (count == 1)
        return { Theme::GoodColor, address, GetClientText(*std::find_if(status.Clients.begin(), status.Clients.end(), is_moving)) };
    u64 speed = 0;
    for (const ServerClient& client : status.Clients)
        speed += is_moving(client) ? client.Speed : 0;
    return { Theme::GoodColor, address, Theme::GetSizeText(speed) + "/s, " + std::to_string(count) + " files" };
}

// ---- the main page

// an empty text is refused
static bool DrawText(const char* id, std::string* value)
{
    char text[MaxLoginLength + 1];
    snprintf(text, sizeof(text), "%s", value->c_str());
    if (!ImGui::InputText(id, text, sizeof(text), ImGuiInputTextFlags_EnterReturnsTrue) || !text[0] || text == *value)
        return false;
    *value = text;
    return true;
}

static void DrawPort(Theme::Settings& rows, int* value)
{
    if (ImGui::IsAnyItemActive())
        g_HasBadPort = false;
    // not InputInt(), that one takes 12.5 as 12. there's space for more than a port has, or a longer number would be cut off to one
    char text[16];
    snprintf(text, sizeof(text), "%d", *value);
    rows.Field("Port", FieldWidth, [&](const char* id)
    {
        if (!ImGui::InputText(id, text, sizeof(text), ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue))
            return false;
        const int before = *value;
        g_HasBadPort = !Settings_ParsePort(text, value);
        return *value != before;
    });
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

static void DrawFolder(Theme::Settings& rows, const std::string& folder)
{
    if (rows.Link("Folder", ShortenPath(folder, FieldWidth).c_str(), g_IsNewPage && g_LastPage == Page_Folders))
    {
        g_Page = Page_Folders;
        Browse(folder);
        if (!g_Browser.CanRead)
            Browse("/");
    }
}

static void DrawState(const StateText& state)
{
    const ImVec2 start = ImGui::GetCursorPos(), screen = ImGui::GetCursorScreenPos();
    Theme::DrawStatusDot(ImVec2(screen.x + 8, screen.y + Theme::RowHeight / 2), state.Color);
    Theme::DrawRowText(screen, 0, NameX, Width - ButtonWidth - Theme::Gap, state.Color, state.Name.c_str(), state.Text.c_str());
    ImGui::SetCursorPos(ImVec2(start.x + Width - ButtonWidth, start.y + (Theme::RowHeight - Theme::ControlHeight) / 2));
    const ImVec2 size(ButtonWidth, Theme::ControlHeight);
    if (g_IsOn ? ImGui::Button("Turn off###on", size) : Theme::MainButton("Turn on###on", size))
        g_IsOn = !g_IsOn;
    Theme::EndRow(start);
    Theme::DrawLine(ImVec2(screen.x, screen.y + Theme::RowHeight - 2 * Theme::GetPixelSize()), Width);
}

static void DrawMain(const ServerStatus& status)
{
    ServerSettings& s = g_Settings.Server;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - (Theme::RowHeight - Theme::ControlHeight) / 2);
    DrawState(GetStateText(status));
    Theme::Settings rows(Width);
    rows.Switch("Turn on with the console", &g_Settings.StartsAtBoot);
    DrawPort(rows, &s.Port);
    rows.Switch("Ask for a login", &s.NeedsLogin);
    ImGui::BeginDisabled(!s.NeedsLogin);
    rows.Field("User name", FieldWidth, [&](const char* id) { return DrawText(id, &s.User); });
    rows.Controls("Password", FieldWidth, [&]
    {
        ImGui::SetNextItemWidth(FieldWidth - NewWidth - Theme::Gap);
        DrawText("##Password", &s.Password);
        ImGui::SameLine(0, Theme::Gap);
        if (ImGui::Button("New", ImVec2(NewWidth, Theme::ControlHeight)))
            s.Password = MakePassword();
    });
    ImGui::EndDisabled();
    DrawFolder(rows, s.Folder);
    rows.Switch("Read-only", &s.IsReadOnly);
    rows.Slider("Disconnect when idle", &s.IdleMinutes, 0, MaxIdleMinutes, [](int minutes) { return minutes == 0 ? "Never" : std::to_string(minutes) + " min"; });
    const bool gets_focus = g_IsNewPage && g_LastPage == Page_Clients;
    if (status.Clients.empty())
        rows.EmptyLink("Connections", "None", gets_focus);
    else if (rows.Link("Connections", std::to_string(status.Clients.size()).c_str(), gets_focus))
        g_Page = Page_Clients;
    ImGui::Dummy(ImVec2(0, 0)); // space for the highlight if there's an error below
}

// ---- the other pages

static void DrawClient(const ServerClient& client)
{
    ImGui::PushID(client.Id);
    const ImVec2 start = ImGui::GetCursorPos();
    const float end = Width - ButtonWidth - Theme::Gap;
    Theme::DrawRowText(ImGui::GetCursorScreenPos(), Width, 0, end, client.File.empty() ? Theme::DimColor : Theme::GoodColor, client.Address.c_str(), GetClientText(client).c_str());
    Theme::DragArea(end);
    ImGui::SetCursorPos(ImVec2(start.x + Width - ButtonWidth, start.y + (Theme::RowHeight - Theme::ControlHeight) / 2));
    if (ImGui::Button("Disconnect", ImVec2(ButtonWidth, Theme::ControlHeight)))
        Server_Disconnect(client.Id);
    Theme::EndRow(start);
    ImGui::PopID();
}

template<typename F> static void DrawList(const char* id, int count, F&& draw_row)
{
    if (g_IsNewPage)
        ImGui::SetNextWindowScroll(ImVec2(0, 0));
    Theme::BeginList(id, Width + Theme::GetScrollbarSpace(count, ShownRows), count, ShownRows);
    for (int i = 0; i < count; i++)
        draw_row(i);
    Theme::EndList();
}

static void DrawClients(const ServerStatus& status)
{
    const StateText state = GetStateText(status);
    const bool goes_back = Theme::DrawPage(Width, PageButtonWidth, state.Color, state.Name.c_str(), state.Text.c_str(), "Back", [&]
    {
        if (status.Clients.empty())
        {
            // as high as one row, or the window would get smaller with the last one
            const ImVec2 start = ImGui::GetCursorPos();
            Theme::DrawLine(ImGui::GetCursorScreenPos(), Width);
            ImGui::SetCursorPosY(start.y + (Theme::RowHeight - ImGui::GetFontSize()) / 2);
            ImGui::TextDisabled("No connections");
            ImGui::SetCursorPos(ImVec2(start.x, start.y + (Theme::RowHeight + Theme::ControlHeight) / 2));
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
    const bool pressed = Theme::RowButton(ImVec2(Width, Theme::RowHeight), true);
    if (gets_focus)
        ImGui::FocusItem();
    Theme::DragList();
    Theme::DrawRowText(screen, Width, Theme::Gap, Width - 32, Theme::DimColor, name, "");
    Theme::DrawChevron(ImVec2(screen.x + Width - 16, screen.y + Theme::RowHeight / 2), ImGui::IsItemHovered());
    Theme::EndRow(start);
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
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Theme::Gap);
        ImGui::BeginDisabled(!b.CanRead);
        if (Theme::MainButton("Use this folder", ImVec2(Width, Theme::ControlHeight)))
        {
            g_Settings.Server.Folder = b.Path;
            g_Page = Page_Main;
        }
        ImGui::EndDisabled();
    };
    const char* text = b.CanRead ? "FTP programs can only open what's in this folder" : "Can't open this folder";
    if (Theme::DrawPage(Width, PageButtonWidth, b.CanRead ? Theme::DimColor : Theme::ErrorColor, ShortenPath(b.Path, Width - PageButtonWidth - Theme::Gap).c_str(), text, "Back", draw))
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
    Theme::Push();
    // in the middle, but on whole pixels even if a list makes it wider
    ImGui::SetNextWindowPos(ImVec2(640 - Width / 2 - ImGui::GetStyle().WindowPadding.x, 40));
    ImGui::SetNextWindowSizeConstraints(ImVec2(Width + 2 * ImGui::GetStyle().WindowPadding.x, 0), ImVec2(FLT_MAX, FLT_MAX));
    if (Theme::BeginWindow("FTP server", ImGuiWindowFlags_NoMove))
    {
        ResetFocus();
        switch (g_Page)
        {
        case Page_Main:    DrawMain(status); break;
        case Page_Clients: DrawClients(status); break;
        case Page_Folders: DrawFolders(); break;
        }
        SaveSettings();
        if (g_HasBadPort)
            ImGui::TextColored(ImColor(Theme::ErrorColor), "The port has to be from 1 to %d", MaxPort);
        if (!g_CanSave)
            ImGui::TextColored(ImColor(Theme::ErrorColor), "Can't read the settings, so changes aren't saved");
        else if (g_HasSaveFailed)
            ImGui::TextColored(ImColor(Theme::ErrorColor), "Can't save that, see /logs/%s.log", OwnName);
    }
    ImGui::End();
    Theme::Pop();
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
    info.OnOpenMenu = [] { g_HasBadPort = false; };
    info.OnDescribe = Describe;
    info.OnStop = Server_Stop;
    return Overlay_Run(info);
}
