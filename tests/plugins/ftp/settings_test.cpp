#include "../../check.h"
#include "../../../plugins/ftp/settings.h"

int main()
{
    Settings settings, read;
    Check(Settings_Parse("", read).empty() && read == settings, "without a file, the defaults are used");
    settings.StartsAtBoot = true;
    settings.Server = { 21, false, "me = you", " p\xC3\xA4ss = word ", true, "/switch/my files", 0 };
    Check(Settings_Parse(Settings_Format(settings).c_str(), read).empty() && read == settings, "everything is kept, also spaces and =");
    Check(Settings_Parse("port=21\r\nuser=pc\r\n", read).empty() && read.Server == ServerSettings{ .Port = 21, .User = "pc" }, "a file from windows works, also without spaces");
    Check(Settings_Parse(" port = 21 \nfolder = /a \nfuture = value", read).empty() && read.Server.Port == 21 && read.Server.Folder == "/a", "extra spaces and unknown keys are fine");
    Check(Settings_Parse("port = 0\nport = 65536\nport = 2x\nport =\nlogin = 2\nuser = \nidle_minutes = -1\nnothing\n = \n", read) == "port" && read == Settings(),
        "wrong values get the default and the first bad key is reported");
    Check(Settings_Parse("folder = files", read) == "folder" && read.Server.Folder.empty(), "an invalid path leaves no folder selected");
    Check(Settings_Parse(("password = " + std::string(MaxLoginLength + 1, 'a')).c_str(), read) == "password" && read.Server.Password.empty(), "the error never includes the password");
    Check(Settings_Parse("read_only = 2\nfolder = /files", read) == "read_only" && read.Server.Folder == "/files", "a bad switch doesn't hide the following setting");
    return CheckResult();
}
