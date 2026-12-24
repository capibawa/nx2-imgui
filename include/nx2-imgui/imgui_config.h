// imgui's settings, mods add a few in mod_config.h. compile everything, imgui's files too, with
// -DIMGUI_USER_CONFIG='"nx2-imgui/imgui_config.h"'
#pragma once
#include <assert.h>
#include <string.h>

// imgui opens links with fork and execvp, which don't exist here
#ifndef IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS
#define IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS
#endif

inline bool g_FontTextureFull;

// a plugin can go on when a letter doesn't fit into the font texture. all other errors stop it, as usual
#ifndef IM_ASSERT
#define IM_ASSERT(_EXPR) \
    (strstr(#_EXPR, "Out of texture memory") == nullptr ? assert(_EXPR) : (_EXPR) ? (void)0 : (void)(g_FontTextureFull = true))
#endif
