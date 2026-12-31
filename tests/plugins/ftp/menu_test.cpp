// taps through the menu of the ftp plugin, with a fake server and a folder on the pc

#include "../../check.h"
#include <dirent.h>
#include <errno.h>

static int g_FoldersLeft = -1, g_EndError;
static dirent* ReadEntry(DIR* dir)
{
    if (g_FoldersLeft == 0)
    {
        errno = EIO;
        return nullptr;
    }
    dirent* entry = readdir(dir);
    if (!entry)
        errno = g_EndError;
    if (g_FoldersLeft > 0 && entry && entry->d_type == DT_DIR && entry->d_name[0] != '.')
        --g_FoldersLeft;
    return entry;
}

#define readdir ReadEntry
#define main RunPlugin
#include "../../../plugins/ftp/main.cpp"
#undef main
#undef readdir
#include "ui.h"
#include <stdarg.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static u64            g_Ns = 1000000000;
static std::string    g_File;
static bool           g_CanWrite = true;
static ServerSettings g_Set;
static bool           g_IsServerOn;
static int            g_SetCount;
static ServerStatus   g_Status;
static u32            g_Disconnected;
static OverlayInfo    g_Info;

u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
void randomGet(void* out, size_t size)
{
    static u8 next = 245;
    for (size_t i = 0; i < size; i++)
        ((u8*)out)[i] = next++;
}
static std::string g_Log;
void Overlay_Log(const char* fmt, ...)
{
    char line[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    g_Log += line;
}
bool Overlay_OpenSdCard() { return true; }
bool Overlay_LoadSettings(char* out, size_t size) { snprintf(out, size, "%s", g_File.c_str()); return true; }
bool Overlay_SaveSettings(const char* text) { if (g_CanWrite) g_File = text; return g_CanWrite; }
Result Overlay_Run(const OverlayInfo& info) { g_Info = info; return 0; }
static int g_Backs;
void Overlay_GoBack() { g_Backs++; }
Result Server_Start() { return 0; }
void Server_Set(const ServerSettings& settings, bool is_on)
{
    g_Set = settings;
    g_IsServerOn = is_on;
    g_SetCount++;
    g_Status.State = is_on ? ServerState_On : ServerState_Off;
}
void Server_Stop() {}
ServerStatus Server_GetStatus() { return g_Status; }
void Server_Disconnect(u32 id) { g_Disconnected = id; }

static void Frames(int count, const InputState& in = {})
{
    while (count-- > 0)
    {
        g_Ns += 50000000;
        Ui_Draw(in, { .Width = 1920, .Height = 1080 }, DrawMenu);
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
            texture->SetStatus(ImTextureStatus_OK);
    }
}

static void Tap(float x, float y)
{
    Frames(3, { .Touching = true, .TouchX = x, .TouchY = y });
    Frames(4);
}

static void Press(u64 button)
{
    Frames(1, { .Buttons = button });
    Frames(4);
}

// in the order of the menu
enum { Row_Boot, Row_Port, Row_Login, Row_User, Row_Password, Row_Folder, Row_ReadOnly, Row_Idle, Row_Clients };

static ImGuiWindow* GetMenu() { return ImGui::FindWindowByName("FTP Server"); }
// the other pages have their title in the place of the window's
static float GetTop() { return (g_Page == Page_Main ? GetMenu()->InnerRect.Min.y + Theme::Detail::TitleSpace : GetMenu()->Pos.y + Theme::WindowPadding) - (Theme::RowHeight - Theme::ControlHeight) / 2; }
static float GetRowY(int row) { return GetTop() + Theme::RowHeight + 8 + (row + 0.5f) * Theme::Settings::Height; }
static void TapRow(int row, float from_right) { Tap(GetMenu()->Pos.x + Theme::WindowPadding + Width - from_right, GetRowY(row)); }
static void TapTopButton() { Tap(GetMenu()->Pos.x + Theme::WindowPadding + Width - 40, GetTop() + Theme::RowHeight / 2); }
static void UseFolder() { Tap(640, GetMenu()->Pos.y + GetMenu()->Size.y - Theme::WindowPadding - Theme::ControlHeight / 2); }
static void TapListRow(int row) { Tap(GetMenu()->Pos.x + 60, GetTop() + Theme::RowHeight + Theme::Detail::TitleSpace + (row + 0.5f) * Theme::RowHeight); }

// on the keyboard
static void TapKey(int x, int y) { Tap(138 + x * 92 + 42, 364 + y * 68 + 30); }
static void TypeDigits(const char* text)
{
    for (; *text != 0; text++)
        TapKey(*text == '0' ? 9 : *text - '1', 0);
}
static void Delete(int count)
{
    while (count-- > 0)
        TapKey(10, 0);
}
static void PressOk() { TapKey(9, 4); }

// on the one for numbers, the first digit replaces the old port
static void TapPortKey(int x, int y) { Tap(414 + x * 92 + 42, 432 + y * 68 + 30); }
static void TypePort(const char* text)
{
    static constexpr const char* rows[] = { "789-", "456.", "123", "0" };
    for (; *text != 0; text++)
        for (int y = 0; y < 4; y++)
            if (const char* key = strchr(rows[y], *text))
                TapPortKey(key - rows[y], y);
}
static void PressPortOk() { TapPortKey(4, 3); }

static bool IsSaved() { return g_File == Settings_Format(g_Settings); }

static void CheckSettings()
{
    const std::string password = g_Set.Password;
    Check(password.size() == PasswordLength && password.find_first_not_of("0123456789") == std::string::npos, "at first it makes up a password");
    Check(g_Settings.Server.Password == password && IsSaved(), "that is kept");
    TapTopButton();
    const bool was_off = !g_IsServerOn;
    TapTopButton();
    Check(was_off && g_IsServerOn, "it can be turned off and on");
    TapRow(Row_Boot, 20);
    Check(!g_Settings.StartsAtBoot && IsSaved() && g_IsServerOn, "the switch for the console's start only counts then");
    TapRow(Row_ReadOnly, 20);
    Check(g_Set.IsReadOnly, "it can be read-only");

    TapRow(Row_Port, 200);
    int count = g_SetCount;
    TypePort("2121");
    Check(g_Set.Port == 5000 && g_SetCount == count, "a port isn't used before all of it was typed");
    PressPortOk();
    Check(g_Set.Port == 2121, "then it is");
    TapRow(Row_Port, Width - 20);
    TypePort("2122");
    PressPortOk();
    Check(g_Set.Port == 2122, "a tap on its name works too");
    bool works = true;
    for (const char* port : { "1", "65535", "2122" })
    {
        TapRow(Row_Port, 200);
        TypePort(port);
        PressPortOk();
        works &= g_Set.Port == atoi(port) && !g_HasBadPort;
    }
    Check(works, "all ports can be used");
    count = g_SetCount;
    TapRow(Row_Port, 200);
    TypePort("80");
    TapPortKey(1, 3); // cancel
    Check(g_SetCount == count && !g_HasBadPort, "or the old one is kept");
    works = true;
    for (const char* port : { "0", "65536", "12.5", "-80", "80-", "4294969418", "99999999999999999999", "." })
    {
        TapRow(Row_Port, 200);
        TypePort(port);
        PressPortOk();
        works &= g_Set.Port == 2122 && g_SetCount == count && g_HasBadPort;
    }
    Check(works, "what isn't a port is refused, and never becomes another one");
    TapRow(Row_ReadOnly, 20);
    TapRow(Row_ReadOnly, 20);
    Check(!g_HasBadPort, "it says so until something else is pressed");

    works = true;
    for (const int row : { Row_Port, Row_User })
    {
        for (int i = 0; i <= 5; i++)
            Frames(1, { .Touching = true, .TouchX = GetMenu()->Pos.x + 36 + i * 10, .TouchY = GetRowY(row) });
        Frames(4);
        works &= ImGui::GetActiveID() == 0;
        TapRow(row, Width - 20);
        works &= ImGui::GetActiveID() != 0;
        Press(HidNpadButton_Minus);
    }
    Check(works, "a finger that moves on the name of a field doesn't open the keyboard, a tap does");

    TapRow(Row_Password, 200);
    Delete(PasswordLength);
    PressOk();
    Check(g_Set.Password == password, "so is an empty password");
    TapRow(Row_Password, 200);
    Delete(PasswordLength);
    count = g_SetCount;
    TypeDigits("4711");
    const bool waits = g_SetCount == count;
    PressOk();
    Check(waits && g_Set.Password == "4711" && IsSaved(), "a new one can be typed");
    TapRow(Row_User, 200);
    Delete(6);
    TypeDigits("7");
    PressOk();
    Check(g_Set.User == "7", "a user name too");
    TapRow(Row_Password, 20);
    Check(g_Set.Password.size() == PasswordLength && g_Set.Password != password, "or it makes up another one");
    TapRow(Row_Login, 20);
    const std::string last = g_Set.Password;
    TapRow(Row_Password, 20);
    Check(!g_Set.NeedsLogin && g_Set.Password == last, "without a login, they can't be changed");
    const bool was_read_only = std::exchange(g_Settings.Server.IsReadOnly, false);
    const ServerStatus is_on = { .State = ServerState_On, .Address = "192.168.1.20" };
    const bool warns = GetStateText(is_on).Text.ends_with("can change files") && GetStateText(is_on).Color == Theme::BusyColor;
    g_Settings.Server.IsReadOnly = true;
    Check(warns && GetStateText(is_on).Text.ends_with("can read files"), "and it says what that means");
    g_Settings.Server.IsReadOnly = was_read_only;
    TapRow(Row_Login, 20);

    TapRow(Row_Idle, ImGui::CalcTextSize("60 min").x + Theme::Gap + Theme::Settings::TrackWidth - 8);
    Check(g_Set.IdleMinutes == 0, "clients can stay as long as they want");
    Press(HidNpadButton_Down); // only shows the highlight
    Press(HidNpadButton_A);
    Press(HidNpadButton_Right);
    const int minutes = g_Set.IdleMinutes;
    Frames(15);
    Check(minutes > 0 && IsSaved(), "with a controller, that is saved although the slider stays active");
    Press(HidNpadButton_Right);
    const bool is_waiting = g_Set.IdleMinutes > minutes && !IsSaved();
    g_Info.OnCloseMenu();
    Check(is_waiting && IsSaved(), "or as soon as the menu closes");
    Press(HidNpadButton_A);
}

static void CheckFolders()
{
    g_FoldersLeft = 1;
    TapRow(Row_Folder, 100);
    g_FoldersLeft = -1;
    Check(!g_Browser.CanRead && g_Browser.Names.empty(), "a failed directory read discards the partial list");
    UseFolder();
    Check(g_Page == Page_Folders, "an unreadable folder can't be shared");
    Press(HidNpadButton_B);
    g_EndError = ENOENT;
    TapRow(Row_Folder, 100);
    g_EndError = 0;
    Check(g_Page == Page_Folders && g_Browser.CanRead && g_Browser.Names == std::vector<std::string>{ "a", "B" }, "the console's end marker keeps the complete folder list");
    TapListRow(1);
    TapListRow(1);
    Check(g_Browser.Path == "/B/inside" && g_Browser.Names.empty(), "a folder can be opened");
    TapListRow(0);
    Check(g_Browser.Path == "/B", "and closed again");
    TapTopButton();
    Check(g_Page == Page_Main && g_Set.Folder == "/", "going back changes nothing");
    const int count = g_SetCount;
    Press(HidNpadButton_Down); // only shows the highlight
    Press(HidNpadButton_A);
    Check(g_Page == Page_Folders && g_SetCount == count, "a controller goes on where it left");
    Press(HidNpadButton_B);
    TapRow(Row_Folder, 100);
    TapListRow(1);
    UseFolder();
    Check(g_Page == Page_Main && g_Set.Folder == "/B", "the one that is open can be used");
    TapRow(Row_Folder, 100);
    Check(g_Browser.Path == "/B", "the next time, it starts there");
    Press(HidNpadButton_Down); // only shows the highlight
    Press(HidNpadButton_A);
    Check(g_Browser.Path == "/", "a controller starts at the first row");
    Press(HidNpadButton_A);
    Check(g_Browser.Path == "/B", "and goes on at the folder it came from");
    const int backs = g_Backs;
    Press(HidNpadButton_B);
    Check(g_Page == Page_Main && g_Backs == backs, "and b goes back");
    Press(HidNpadButton_B);
    Check(g_Page == Page_Main && g_Backs == backs + 1, "from the first page, it leaves the menu");
    TapRow(Row_Folder, 100);
    g_Info.OnCloseMenu();
    g_Info.OnOpenMenu();
    Frames(5);
    Check(g_Page == Page_Main, "the menu always opens with the first page");
    rename("sdmc:/B", "sdmc:/C");
    TapRow(Row_Folder, 100);
    Check(g_Browser.Path == "/" && g_Browser.CanRead && g_Browser.MissingFolder, "if it's gone, it starts at the top with a warning");
    Press(HidNpadButton_B);
    Check(g_Set.Folder == "/B", "back doesn't expose the rest of the card");
}

static void CheckState()
{
    const auto get = [] { return GetStateText(g_Status); };
    Check(get().Name == "No network" && g_Info.OnGetDot() == OverlayDot_Busy, "it says when there is no network");
    g_Status.Address = "192.168.1.20";
    Check(get().Name == "ftp://192.168.1.20:2122", "it shows what to type on the pc");
    Check(strcmp(Describe(), "192.168.1.20:2122") == 0 && g_Info.OnGetDot() == OverlayDot_Good, "without the start in the list of plugins, with a green dot");
    g_Status.Error = ServerError_Port;
    Check(get().Color == Theme::ErrorColor && get().Name == "Can't use port 2122" && g_Info.OnGetDot() == OverlayDot_Error, "and what is wrong");
    g_Status.Error = ServerError_None;

    TapRow(Row_Clients, 100);
    Check(g_Page == Page_Main, "without connections, there is no list of them");
    g_Status.Clients = { { 3, "192.168.1.30", "", false, 0, 0, 0 }, { 5, "192.168.1.31", "/files/a.bin", false, 50000000, 100000000, 12300000 } };
    Check(get().Text == "Sending 50%, 12.3 MB/s: a.bin", "it shows what moves");
    g_Status.Clients.push_back({ 6, "192.168.1.32", "/files/b.bin", true, 32, 0, 100000 });
    Check(get().Text == "12.4 MB/s, 2 files", "only active transfers contribute to the count and speed");
    g_Status.Clients.pop_back();
    TapRow(Row_Clients, 100);
    Check(g_Page == Page_Clients, "with some, there is");
    Tap(GetMenu()->Pos.x + Theme::WindowPadding + Width - 40, GetTop() + Theme::RowHeight * 2.5f + Theme::Detail::TitleSpace);
    Check(g_Disconnected == 5, "one can be disconnected");
    g_Status.Clients.clear();
    Frames(3);
    Press(HidNpadButton_Down);
    Press(HidNpadButton_A);
    Check(g_Page == Page_Main, "after the last one, a controller can still go back");
    g_Status.Clients = { { 3, "192.168.1.30", "", false, 0, 0, 0 } };
    Frames(3);
    for (int i = 0; i < 12; i++)
        Press(HidNpadButton_Down);
    const ImGuiID row = ImGui::GetCurrentContext()->NavId;
    const bool was_link = row == ImGui::GetIDWithSeed("Connections", nullptr, GetMenu()->ID);
    g_Status.Clients.clear();
    Frames(5);
    Press(HidNpadButton_A);
    Check(was_link && g_IsServerOn && g_Page == Page_Main && ImGui::GetCurrentContext()->NavId == row, "the highlight stays when the last one leaves, or a would turn the server off");
    g_Status.Clients = { { 3, "192.168.1.30", "", false, 0, 0, 0 } };
    Frames(3);
    Press(HidNpadButton_A);
    const bool opened = g_Page == Page_Clients;
    g_Status.Clients.clear();
    Frames(5);
    Press(HidNpadButton_B);
    const bool is_back = g_Page == Page_Main && ImGui::GetCurrentContext()->NavId == row;
    Press(HidNpadButton_A);
    Check(opened && is_back && g_IsServerOn, "and also if they left while the list was open");
    Press(HidNpadButton_Up);
    Check(ImGui::GetCurrentContext()->NavId != row && ImGui::GetCurrentContext()->NavId != 0, "a controller can go on from there");
}

int main()
{
    char folder[] = "/tmp/ftp_menu_test.XXXXXX";
    if (mkdtemp(folder) == nullptr || chdir(folder) != 0)
        return 1;
    for (const char* path : { "sdmc:", "sdmc:/a", "sdmc:/B", "sdmc:/B/inside" })
        mkdir(path, 0700);
    if (FILE* f = fopen("sdmc:/file", "w"))
        fclose(f);
    g_File = "at_boot = 1\n";
    RunPlugin();
    Check(g_SetCount == 0, "nothing uses the sd card while the console starts");
    g_Info.OnStart();
    Check(g_IsServerOn, "then it's turned on without the menu");
    Ui_Init();
    Frames(5);
    CheckSettings();
    CheckState();
    CheckFolders();
    g_CanWrite = false;
    TapRow(Row_ReadOnly, 20);
    Check(g_Save.Failed && !g_Set.IsReadOnly, "if it can't be saved, it still works");
    for (char name[] = "sdmc:/long0"; name[10] <= '9'; name[10]++)
        mkdir(name, 0700);
    TapRow(Row_Folder, 100);
    Check(g_Browser.Names.size() > ShownRows && GetMenu()->Pos.y + GetMenu()->Size.y <= 720, "a long list of folders fits on the screen with the error");
    Press(HidNpadButton_B);
    for (char name[] = "sdmc:/long0"; name[10] <= '9'; name[10]++)
        rmdir(name);
    g_CanWrite = true;
    TapRow(Row_ReadOnly, 20);
    Check(!g_Save.Failed && g_Set.IsReadOnly && IsSaved(), "and the next change is saved again");
    const std::string broken = "at_boot = 1\nlogin = 0\nfolder = files\n";
    g_File = broken;
    g_Info.OnStart();
    Frames(5);
    g_Info.OnCloseMenu();
    Check(!g_IsServerOn && g_Save.LoadError.find("folder") != std::string::npos && g_File == broken && strcmp(Describe(), "Check settings") == 0 && g_Info.OnGetDot() == OverlayDot_Error,
        "a bad folder never starts sharing the whole card or overwrites the file");
    TapTopButton();
    Check(!g_IsServerOn, "turn on waits for a folder");
    TapRow(Row_Folder, 100);
    TapListRow(0);
    UseFolder();
    TapTopButton();
    Check(g_IsServerOn && g_Set.Folder == "/a" && g_File == broken, "a chosen folder can be shared without replacing the broken settings");
    g_File = "password = secret" + std::string(MaxLoginLength, 'a');
    g_Info.OnStart();
    Check(g_Log.find("Invalid 'password'") != std::string::npos && g_Log.find("secret") == std::string::npos && g_Save.LoadError.find("secret") == std::string::npos,
        "only the key goes into the log and the warning");
    ImGui::DestroyContext();
    if (chdir("/") == 0 && system((std::string("rm -r ") + folder).c_str()) != 0)
        return 1;
    return CheckResult();
}
