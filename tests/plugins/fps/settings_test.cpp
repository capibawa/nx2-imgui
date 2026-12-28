#include "settings.h"
#include "../../check.h"

int main()
{
    Settings changed, read;
    changed.Shown = 0;
    changed.Corner = 3;
    changed.TextSize = 2;
    changed.Background = 100;
    changed.Layout = changed.Lows = changed.CpuLoad = changed.Temperature = 2;
    changed.Graph = changed.GpuLoad = changed.Battery = 0;
    Check(Settings_Parse(Settings_Format(changed).c_str(), read).empty() && read == changed, "all settings survive saving and loading");
    Check(Settings_Parse("", read).empty() && read == Settings(), "no file means the defaults");
    Check(Settings_Parse("shown = 0x1\nlayout = 2.5\ngraph = 4294967296\nbattery =\n0\n", read) == "shown" && read == Settings(),
        "an invalid number can't turn off a setting or consume the next line");

    Settings corner;
    corner.Corner = 2;
    Check(Settings_Parse("corner = 4\ncorner = 2\r\ntext_size = -1\nbackground = lots\nsomething_from_a_newer_version = 1\n\n= 3", read) == "corner" && read == corner,
        "the first bad key is reported and valid fields still count");

    Settings old;
    old.CpuLoad = CpuLoad_Off;
    old.TextSize = 2;
    Check(Settings_Parse("shown = 1\ncorner = 0\ntext_size = 2\nbackground = 70\nframe_time = 0\ngraph = 1\ncpu_load = 0\n", read).empty() && read == old, "a file from version 0.3.0 still works");
    return CheckResult();
}
