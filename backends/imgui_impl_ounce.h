// dear imgui platform backend for libounce (switch 2)
// use it with a renderer backend like imgui_impl_drako3d

#pragma once
#include "imgui.h"
#ifndef IMGUI_DISABLE
#include <switch.h>

struct ImGui_ImplOunce_InitInfo
{
    NWindow*    Window; // NULL: nwindowGetDefault()
    PadState*   Pad;    // call padUpdate() on it every frame, before ImGui_ImplOunce_NewFrame()
    bool        EnableJoyConMouse;
    bool        EnableSoftwareKeyboard;
};

// call before hidInitializeTouchScreen()
IMGUI_IMPL_API Result       ImGui_ImplOunce_Init(const ImGui_ImplOunce_InitInfo* info);
IMGUI_IMPL_API void         ImGui_ImplOunce_Shutdown();

// blocks while the software keyboard is open, so get the window size after this.
// returns an error if the keyboard can't be shown
IMGUI_IMPL_API Result       ImGui_ImplOunce_NewFrame();

// adds the system fonts as one font. valid until ImGui_ImplOunce_Shutdown()
IMGUI_IMPL_API Result       ImGui_ImplOunce_AddSharedFonts(float size_pixels);

#endif
