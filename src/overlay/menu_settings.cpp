#include "menu_settings.h"
#include "nx2-imgui/overlay.h"
#include <stdio.h>
#include <string.h>

// older files only have check_for_updates
static bool Parse(char* text, MenuTheme& theme, bool& checks)
{
    char* rest = nullptr;
    for (char* line = strtok_r(text, "\r\n", &rest); line != nullptr; line = strtok_r(nullptr, "\r\n", &rest))
    {
        char key[32], value[32], extra;
        if (sscanf(line, " %31[^= \t] = %31s %c", key, value, &extra) != 2)
            return false;
        if (strcmp(key, "check_for_updates") == 0 && (strcmp(value, "0") == 0 || strcmp(value, "1") == 0))
            checks = value[0] == '1';
        else if (strcmp(key, "theme") == 0)
        {
            if (strcmp(value, "system") == 0)
                theme = MenuTheme_System;
            else if (strcmp(value, "dark") == 0)
                theme = MenuTheme_Dark;
            else if (strcmp(value, "light") == 0)
                theme = MenuTheme_Light;
            else
                return false;
        }
        else
            return false;
    }
    return true;
}

void MenuSettings::Load()
{
    if (m_IsLoaded)
        return;
    m_IsLoaded = true;
    char text[256];
    if (!Overlay_LoadSettings(text, sizeof(text)))
    {
        Error = "Can't read the settings, see /logs/nx2-imgui.log";
        return;
    }
    MenuTheme theme = MenuTheme_System;
    bool checks = false;
    if (!Parse(text, theme, checks))
    {
        Error = "Invalid settings in /config/nx2-imgui/config.ini";
        Overlay_Log("%s, changes won't be saved", Error);
        return;
    }
    Theme = theme;
    ChecksDaily = checks;
    m_CanSave = true;
}

void MenuSettings::Save(MenuTheme theme, bool checks)
{
    if (!m_CanSave)
        return;
    char text[80];
    const char* name = theme == MenuTheme_System ? "system" : theme == MenuTheme_Dark ? "dark" : "light";
    snprintf(text, sizeof(text), "check_for_updates = %d\ntheme = %s\n", checks, name);
    if (!Overlay_SaveSettings(text))
    {
        Error = "Can't save that, see /logs/nx2-imgui.log";
        return;
    }
    Theme = theme;
    ChecksDaily = checks;
    Error = nullptr;
}
