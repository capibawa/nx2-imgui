// what can be set in the overlay's own menu, and its file on the sd card
#pragma once
#include "../common/link.h"

enum MenuTheme
{
    MenuTheme_System, // that of the console
    MenuTheme_Dark,
    MenuTheme_Light,
};

// what is in the file
struct MenuChoices
{
    MenuTheme Theme = MenuTheme_System;
    bool      ChecksDaily = false;
    char      HoldPlugin[sizeof(LinkConnect::Name)] = ""; // its menu opens when c is held. empty for the list
};

struct MenuSettings : MenuChoices
{
    const char* Error = nullptr; // why the file wasn't read or saved

    void Load();
    void SetTheme(MenuTheme theme);
    void SetChecksDaily(bool checks);
    void SetHoldPlugin(const char* name);
    bool IsLight(bool system_light) const { return Theme == MenuTheme_System ? system_light : Theme == MenuTheme_Light; }

private:
    bool m_IsLoaded = false, m_CanSave = false;
    void Save(const MenuChoices& choices);
};
