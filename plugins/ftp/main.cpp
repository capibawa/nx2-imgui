// an ftp server for the sd card, and its menu

#include "autosave.h"
#include "bundled.h"
#include "directory.h"
#include "nx2-imgui/theme/settings.h"
#include "settings.h"
#include <algorithm>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <utility>

// at most. the server needs 2 MB for the network, 1 MB for its threads and up to 7 MB for transfers. the menu gets the rest
extern "C" { size_t __nx_heap_size = 0xE00000; }

static constexpr char  OwnName[] = "nx2-imgui-ftp";
static const std::string AddressStart = "ftp://";
static constexpr float Width = 560, FieldWidth = 280, ButtonWidth = 128, NewWidth = 64;
static constexpr float ShownRows = 7.5f; // half of one shows that there are more
static constexpr int   PasswordLength = 8;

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

static Settings g_Settings;
static AutoSave<Settings> g_Save(OwnName);
static bool     g_IsOn;
static bool     g_HasBadPort; // was typed, until something else is pressed
static Page     g_Page, g_LastPage;
static bool     g_IsNewPage; // or another folder

static struct
{
    std::string              Path, LastPath;
    std::vector<std::string> Names; // of the folders in it
    bool                     CanRead, MissingFolder;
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
    g_Save.Load<2048>(g_Settings);
    if (!g_Save.CanSave())
        g_Settings.StartsAtBoot = false;
    if (g_Settings.Server.Password.empty())
        g_Settings.Server.Password = MakePassword();
    g_IsOn = g_Settings.StartsAtBoot;
    Server_Set(g_Settings.Server, g_IsOn);
}

// ---- texts

// a long name is cut off at the end, so it comes last
static std::string GetClientText(const ServerClient& client)
{
    if (client.File.empty())
        return "Connected";
    const std::string done = client.Size != 0 ? std::to_string(client.Moved * 100 / client.Size) + '%' : Theme::GetSizeText(client.Moved);
    const std::string speed = Theme::GetSizeText(client.Speed);
    const size_t name = client.File.rfind('/') + 1;
    std::string text;
    text.reserve(16 + done.size() + speed.size() + client.File.size() - name);
    text.append(client.IsUpload ? "Receiving " : "Sending ").append(done).append(", ").append(speed).append("/s: ");
    text.append(client.File, name);
    return text;
}

static StateText GetErrorText(const ServerStatus& status)
{
    char text[96];
    snprintf(text, sizeof(text), "Error 0x%x. See /logs/%s.log", status.Code, OwnName);
    switch (status.Error)
    {
    case ServerError_SdCard:   return { Theme::ErrorColor, "Can't open the SD card", text };
    case ServerError_Port:     return { Theme::ErrorColor, "Can't use port " + std::to_string(g_Settings.Server.Port), "Choose a different port." };
    case ServerError_NoFolder: return { Theme::ErrorColor, "Can't open the shared folder", "Choose another folder on the SD card." };
    default:                   return { Theme::ErrorColor, "Can't use the network", text };
    }
}

static OverlayDot GetDot(const ServerStatus& status)
{
    if (status.State == ServerState_Off)
        return g_Save.CanSave() ? OverlayDot_None : OverlayDot_Error;
    if (status.Error != ServerError_None)
        return OverlayDot_Error;
    return status.State == ServerState_Starting || status.Address.empty() ? OverlayDot_Busy : OverlayDot_Good;
}

static StateText GetStateText(const ServerStatus& status)
{
    switch (GetDot(status))
    {
    case OverlayDot_None:
        return { Theme::DimColor, "Off", "Turn on to share the selected folder." };
    case OverlayDot_Error:
        if (status.State != ServerState_Off)
            return GetErrorText(status);
        return { Theme::ErrorColor, "Check settings", g_Settings.Server.Folder.empty() ? "Choose a folder before sharing." : "Review login and folder before sharing." };
    case OverlayDot_Busy:
        if (status.State == ServerState_Starting)
            return { Theme::BusyColor, "Starting...", "" };
        return { Theme::BusyColor, "No network", "Connect the console to your network" };
    case OverlayDot_Good:
        break;
    }
    StateText state = { Theme::GoodColor, AddressStart + status.Address + ':' + std::to_string(g_Settings.Server.Port), "On" };
    const ServerClient* transfer = nullptr;
    int count = 0;
    u64 speed = 0;
    for (const ServerClient& client : status.Clients)
    {
        if (client.File.empty())
            continue;
        transfer = &client;
        count++;
        speed += client.Speed;
    }
    if (count == 0 && !g_Settings.Server.NeedsLogin)
    {
        state.Color = Theme::BusyColor;
        state.Text = g_Settings.Server.IsReadOnly ? "Anyone on this network can read files" : "Anyone on this network can change files";
    }
    else if (count == 1)
        state.Text = GetClientText(*transfer);
    else if (count > 1)
        state.Text = Theme::GetSizeText(speed) + "/s, " + std::to_string(count) + " files";
    return state;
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

static void Browse(const std::string& path, bool opening = false)
{
    g_Browser = { path, g_Browser.Path };
    if (!Overlay_OpenSdCard())
        return;
    const int error = ListDirectory(("sdmc:" + path).c_str(), [](const dirent& entry)
    {
        if (entry.d_type == DT_DIR && strcmp(entry.d_name, ".") != 0 && strcmp(entry.d_name, "..") != 0)
            g_Browser.Names.push_back(entry.d_name);
    });
    if (error)
    {
        g_Browser.Names.clear();
        if (opening && path != "/" && (error == ENOENT || error == ENOTDIR))
        {
            Browse("/");
            g_Browser.MissingFolder = true;
        }
        else
            Overlay_Log("can't list %s: errno %d", path.c_str(), error);
        return;
    }
    g_Browser.CanRead = true;
    std::sort(g_Browser.Names.begin(), g_Browser.Names.end(), [](const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
}

// the end of a path says the most. width is for the current font
static std::string ShortenPath(const std::string& path, float width)
{
    const char* first = path.c_str(), *end = first + path.size();
    if (ImGui::CalcTextSize(first, end).x <= width)
        return path;
    width -= ImGui::CalcTextSize("...").x;
    while (end > first)
    {
        const char* prev = ImTextFindPreviousUtf8Codepoint(first, end);
        width -= ImGui::CalcTextSize(prev, end).x;
        if (width < 0)
            break;
        end = prev;
    }
    return std::string("...") + end;
}

static void DrawFolder(Theme::Settings& rows, const std::string& folder)
{
    const bool is_pressed = rows.Link("Folder", folder.empty() ? "Choose a folder" : ShortenPath(folder, FieldWidth).c_str());
    if (g_IsNewPage && g_LastPage == Page_Folders)
        ImGui::FocusItem();
    if (is_pressed)
    {
        g_Page = Page_Folders;
        Browse(folder.empty() ? "/" : folder, true);
    }
}

static void DrawState(const StateText& state)
{
    Theme::Header({ .Name = state.Name.c_str(), .Text = state.Text.c_str(), .Color = state.Color, .HasDot = true }, Width, ButtonWidth, []
    {
        const ImVec2 size(ButtonWidth, 0);
        ImGui::BeginDisabled(g_Settings.Server.Folder.empty());
        if (g_IsOn ? Theme::Button("Turn off###on", size) : Theme::MainButton("Turn on###on", size))
            g_IsOn = !g_IsOn;
        ImGui::EndDisabled();
    });
}

static void DrawMain(const ServerStatus& status)
{
    ServerSettings& s = g_Settings.Server;
    DrawState(GetStateText(status));
    Theme::Settings rows(Width);
    ImGui::BeginDisabled(!g_Save.CanSave());
    rows.Switch("Turn on with the console", &g_Settings.StartsAtBoot);
    ImGui::EndDisabled();
    DrawPort(rows, &s.Port);
    rows.Switch("Ask for a login", &s.NeedsLogin);
    ImGui::BeginDisabled(!s.NeedsLogin);
    rows.Field("User name", FieldWidth, [&](const char* id) { return DrawText(id, &s.User); });
    rows.Controls("Password", FieldWidth, [&]
    {
        ImGui::SetNextItemWidth(FieldWidth - NewWidth - Theme::Gap);
        DrawText("##Password", &s.Password);
        ImGui::SameLine();
        if (Theme::Button("New", ImVec2(NewWidth, 0)))
            s.Password = MakePassword();
    });
    ImGui::EndDisabled();
    DrawFolder(rows, s.Folder);
    rows.Switch("Read-only", &s.IsReadOnly);
    rows.Slider("Disconnect when idle", &s.IdleMinutes, 0, MaxIdleMinutes, [](int minutes) { return minutes == 0 ? "Never" : std::to_string(minutes) + " min"; });
    if (status.Clients.empty())
        rows.Text("Connections", "None");
    else if (rows.Link("Connections", std::to_string(status.Clients.size()).c_str()))
        g_Page = Page_Clients;
    if (g_IsNewPage && g_LastPage == Page_Clients)
        ImGui::FocusItem();
}

// ---- the other pages

static void DrawClient(const ServerClient& client)
{
    ImGui::PushID(client.Id);
    const std::string text = GetClientText(client);
    Theme::Row({ .Name = client.Address.c_str(), .Text = text.c_str(), .Color = client.File.empty() ? Theme::DimColor : Theme::GoodColor, .Id = "" }, ButtonWidth, [&]
    {
        if (Theme::Button("Disconnect", ImVec2(ButtonWidth, 0)))
            Server_Disconnect(client.Id);
    });
    ImGui::PopID();
}

template<typename F> static void DrawList(const char* id, int count, F&& draw_row)
{
    if (g_IsNewPage)
        ImGui::SetNextWindowScroll(ImVec2(0, 0));
    Theme::BeginList(id, Width, count, ShownRows);
    for (int i = 0; i < count; i++)
        draw_row(i);
    Theme::EndList();
}

static void DrawClients(const ServerStatus& status)
{
    const StateText state = GetStateText(status);
    const bool goes_back = Theme::Page({ state.Name.c_str(), state.Text.c_str(), state.Color }, Width, [&]
    {
        if (status.Clients.empty())
            Theme::EmptyList("No connections", Width);
        else
            DrawList("clients", status.Clients.size(), [&](int i) { DrawClient(status.Clients[i]); });
    });
    if (goes_back)
        g_Page = Page_Main;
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
                const char* name = is_parent ? ".." : b.Names[i - has_parent].c_str();
                const bool pressed = Theme::RowLink({ name });
                if (!pressed && !(g_IsNewPage && g_LastPage == Page_Folders))
                    return;
                const std::string path = is_parent ? b.Path.substr(0, std::max<size_t>(b.Path.rfind('/'), 1)) : (has_parent ? b.Path : "") + '/' + name;
                if (pressed)
                    next = path;
                else if (path == b.LastPath)
                    ImGui::FocusItem();
            });
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Theme::Gap);
        ImGui::BeginDisabled(!b.CanRead);
        if (Theme::MainButton("Use this folder", ImVec2(Width, 0)))
        {
            g_Settings.Server.Folder = b.Path;
            g_Page = Page_Main;
        }
        ImGui::EndDisabled();
    };
    static constexpr float path_width = 448; // next to the button
    const char* text = !b.CanRead ? "Can't read this folder" : b.MissingFolder ? "Saved folder missing. Choose another." : "Only this folder and its contents are shared.";
    const ImU32 color = !b.CanRead ? Theme::ErrorColor : b.MissingFolder ? Theme::BusyColor : Theme::DimColor;
    ImGui::PushFont(nullptr, Theme::Detail::TitleTextSize);
    const std::string path = ShortenPath(b.Path, path_width);
    ImGui::PopFont();
    if (Theme::Page({ path.c_str(), text, color }, Width, draw))
        g_Page = Page_Main;
    if (!next.empty())
        Browse(next);
}

// ---- the menu

// or it would stay at a button that is gone. what was pressed to leave a page gets it back
static void ResetFocus()
{
    static Page page;
    static std::string path;
    g_LastPage = std::exchange(page, g_Page);
    g_IsNewPage = g_LastPage != page || path != g_Browser.Path;
    if (!g_IsNewPage)
        return;
    path = g_Browser.Path;
    Bundled::FocusFirstItem();
}

static void DrawMenu()
{
    const ServerStatus status = Server_GetStatus();
    const Settings before = g_Settings;
    const bool was_on = g_IsOn, is_first_page = g_Page == Page_Main;
    // in the middle, but on whole pixels even if a list makes it wider
    ImGui::SetNextWindowPos(ImVec2(640 - Width / 2 - Theme::WindowPadding, 32)); // a long list with an error below it just fits
    ImGui::SetNextWindowSizeConstraints(ImVec2(Width + 2 * Theme::WindowPadding, 0), ImVec2(FLT_MAX, FLT_MAX));
    if (Theme::BeginWindow("FTP Server", nullptr, ImGuiWindowFlags_NoMove))
    {
        ResetFocus();
        switch (g_Page)
        {
        case Page_Main:    DrawMain(status); break;
        case Page_Clients: DrawClients(status); break;
        case Page_Folders: DrawFolders(); break;
        }
        g_Save.Update(g_Settings, before);
        const std::string error = g_HasBadPort ? "Enter a port from 1 to " + std::to_string(MaxPort) + "." : g_Save.GetError();
        // elsewhere, what is in the file doesn't matter
        if (!error.empty() && (g_Page == Page_Main || g_Save.CanSave()))
            Theme::Footer([&] { Theme::FooterHint(error.c_str(), Width, Theme::ErrorColor); });
    }
    Bundled::EndWindow(is_first_page);
    if (was_on != g_IsOn || before.Server != g_Settings.Server)
        Server_Set(g_Settings.Server, g_IsOn);
}

static const char* Describe()
{
    static std::string text;
    text = GetStateText(Server_GetStatus()).Name;
    // there isn't much space
    if (text.starts_with(AddressStart))
        text.erase(0, AddressStart.size());
    return text.c_str();
}

int main()
{
    if (const Result rc = Server_Start(); R_FAILED(rc))
        return rc;
    OverlayInfo info = Bundled::Info(OwnName, "FTP Server", DrawMenu);
    info.OnOpenMenu = []
    {
        g_HasBadPort = false;
        g_Page = Page_Main; // the list of folders can be old
    };
    info.OnDescribe = Describe;
    info.OnGetDot = [] { return GetDot(Server_GetStatus()); };
    info.OnStop = Server_Stop;
    info.OnStart = LoadSettings;
    info.OnCloseMenu = [] { g_Save.Save(g_Settings); };
    return Overlay_Run(info);
}
