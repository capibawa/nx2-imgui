#include "menu_settings.h"
#include "../plugin/config.h"
#include "nx2-imgui/overlay.h"
#include <stdio.h>

static bool ParseField(std::string_view name, std::string_view value, MenuChoices& out)
{
    if (name == "check_for_updates")
        return Config::ParseNumber(value, 0, 1, &out.ChecksDaily);
    if (name == "hold_c")
    {
        if (value.size() >= sizeof(out.HoldPlugin))
            return false;
        out.HoldPlugin[value.copy(out.HoldPlugin, sizeof(out.HoldPlugin) - 1)] = 0;
        return true;
    }
    if (name != "theme")
        return false;
    if (value == "system")
        out.Theme = MenuTheme_System;
    else if (value == "dark")
        out.Theme = MenuTheme_Dark;
    else if (value == "light")
        out.Theme = MenuTheme_Light;
    else
        return false;
    return true;
}

// older files don't have all of them
static bool Parse(const char* text, MenuChoices& out)
{
    // not what Read returns, that is empty for a line without a name too
    bool ok = true;
    Config::Read(text, [&](std::string_view name, std::string_view value)
    {
        ok &= ParseField(name, Config::Trim(value), out);
        return true;
    });
    return ok;
}

void MenuSettings::Load()
{
    if (m_IsLoaded)
        return;
    m_IsLoaded = true;
    char text[256];
    if (!Overlay_LoadSettings(text, sizeof(text)))
    {
        Error = "Can't read settings. See /logs/nx2-imgui.log";
        return;
    }
    MenuChoices choices;
    if (!Parse(text, choices))
    {
        Error = "Invalid settings in /config/nx2-imgui/config.ini";
        Overlay_Log("%s, so changes won't be saved", Error);
        return;
    }
    static_cast<MenuChoices&>(*this) = choices;
    m_CanSave = true;
}

void MenuSettings::SetTheme(MenuTheme theme)
{
    MenuChoices choices = *this;
    choices.Theme = theme;
    Save(choices);
}

void MenuSettings::SetChecksDaily(bool checks)
{
    MenuChoices choices = *this;
    choices.ChecksDaily = checks;
    Save(choices);
}

void MenuSettings::SetHoldPlugin(const char* name)
{
    MenuChoices choices = *this;
    snprintf(choices.HoldPlugin, sizeof(choices.HoldPlugin), "%s", name);
    Save(choices);
}

void MenuSettings::Save(const MenuChoices& choices)
{
    if (!m_CanSave)
        return;
    std::string text;
    Config::Add(text, "check_for_updates", choices.ChecksDaily);
    Config::Add(text, "theme", choices.Theme == MenuTheme_System ? "system" : choices.Theme == MenuTheme_Dark ? "dark" : "light");
    // 0.10.0 and older don't know it, and refuse the whole file
    if (*choices.HoldPlugin)
        Config::Add(text, "hold_c", choices.HoldPlugin);
    if (!Overlay_SaveSettings(text.c_str()))
    {
        Error = "Can't save settings. See /logs/nx2-imgui.log";
        return;
    }
    static_cast<MenuChoices&>(*this) = choices;
    Error = nullptr;
}
