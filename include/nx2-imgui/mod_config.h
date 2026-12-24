// imgui's settings in games. compile everything, imgui's files too, with -DIMGUI_USER_CONFIG='"nx2-imgui/mod_config.h"'
#pragma once
#include "imgui_config.h"

#if defined(__DEVKITA64__) && defined(__cpp_threadsafe_static_init)
#error "compile everything with -fno-threadsafe-statics, or the game stops at the first window"
#endif

// newlib has no files, clock or console there
#define IMGUI_DISABLE_FILE_FUNCTIONS
#define IMGUI_DISABLE_TIME_FUNCTIONS
inline void Mod_NoConsole(const char*, ...) {}
#define IMGUI_DEBUG_PRINTF Mod_NoConsole
