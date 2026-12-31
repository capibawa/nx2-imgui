#pragma once

// a 120 hz screen for games that can't ask for it. only while the plugin's hud is on, but that can be empty. from the thread
// that draws. an older nx2-imgui.nso ignores it
void Plugin_Ask120Hz(bool ask);
