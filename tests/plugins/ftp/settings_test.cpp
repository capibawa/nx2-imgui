#include "../../check.h"
#include "../../../plugins/ftp/settings.h"

int main()
{
    Settings settings;
    Check(Settings_Parse("") == settings, "without a file, the defaults are used");
    settings.StartsAtBoot = true;
    settings.Server = { 21, false, "me = you", " p\xC3\xA4ss = word ", true, "/switch/my files", 8, 0 };
    Check(Settings_Parse(Settings_Format(settings).c_str()) == settings, "everything is kept, also spaces and =");
    Check(Settings_Parse("port=21\r\nuser=pc\r\n").Server == ServerSettings{ .Port = 21, .User = "pc" }, "a file from windows works, also without spaces");
    Check(Settings_Parse(" port = 21 \nfolder = /a ").Server.Port == 21, "or with too many");
    Check(Settings_Parse("port = 0\nport = 65536\nport = 2x\nport =\nlogin = 2\nuser = \nfolder = files\nconnections = 9\nidle_minutes = -1\nnothing\n = \n") == Settings(), "wrong values get the default");
    Check(Settings_Parse(("password = " + std::string(MaxLoginLength + 1, 'a')).c_str()).Server.Password.empty(), "also a password that doesn't fit into the menu");
    return CheckResult();
}
