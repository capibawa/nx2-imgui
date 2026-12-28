// the overlay's own window: plugin list, settings and updates
#pragma once
#include "menu_settings.h"
#include "plugins.h"

// each time the menu is opened
void    Menu_Open();
// open is the plugin whose menu doesn't show yet, or null for the list. returns the one that should be open now
Plugin* Menu_Draw(Plugin* open, MenuSettings& settings);
