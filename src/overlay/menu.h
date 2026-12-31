// the overlay's own window: plugin list, settings and updates
#pragma once
#include "menu_settings.h"
#include "plugins.h"

// each time the list is opened, also from a plugin
void    Menu_Open();
// tells the pages apart, for the one that is drawn next
int     Menu_GetPage();
// open is the plugin whose menu doesn't show yet, or null for the list. returns the one that should be open now.
// out_goes_back is set if b was pressed in the list, or while it waits for a plugin
Plugin* Menu_Draw(Plugin* open, MenuSettings& settings, bool* out_goes_back);
