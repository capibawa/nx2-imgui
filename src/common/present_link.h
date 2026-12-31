// for code in a game. the sdk has a function that it calls for each picture, whatever the game draws with
#pragma once
#include "nx2-imgui/links.h"
#include <initializer_list>

// the first argument is the window. returns the sdk's own one, or null if no link to it can change
inline void* ReplacePresentBuffer(void* function)
{
    // PresentNativeWindowBuffer in nn::gs, or LayerNativeWindow::PresentBuffer in nn::vi. the rest of the names isn't always the same
    for (const char* part : { "PresentNativeWindowBuffer", "LayerNativeWindow13PresentBuffer" })
        if (const char* name = Links_FindName(part))
        {
            Link link = { name, function, nullptr };
            Links_Replace(&link, 1, true);
            if (link.Original != nullptr)
                return link.Original;
        }
    return nullptr;
}
