#include "settings.h"
#include "../check.h"
#include <string.h>

int main()
{
    Settings changed;
    changed.Shown = 0;
    changed.Corner = 3;
    changed.TextSize = 2;
    changed.Background = 100;
    changed.FrameTime = changed.Graph = changed.CpuLoad = 0;
    char text[1024];
    Settings_Format(changed, text, sizeof(text));
    Check(Settings_Parse(text) == changed, "all settings survive saving and loading");
    Check(Settings_Parse("") == Settings(), "no file means the defaults");

    Settings corner;
    corner.Corner = 2;
    Check(Settings_Parse("corner = 4\ncorner = 2\r\ntext_size = -1\nbackground = lots\nsomething_from_a_newer_version = 1\n\n= 3") == corner,
        "what's wrong is ignored, the rest still counts");
    return CheckResult();
}
