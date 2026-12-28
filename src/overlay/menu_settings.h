// what can be set in the overlay's own menu, and its file on the sd card
#pragma once

enum MenuTheme
{
    MenuTheme_System, // that of the console
    MenuTheme_Dark,
    MenuTheme_Light,
};

struct MenuSettings
{
    MenuTheme   Theme = MenuTheme_System;
    bool        ChecksDaily = false;
    const char* Error = nullptr; // why the file wasn't read or saved

    void Load();
    void SetTheme(MenuTheme theme) { Save(theme, ChecksDaily); }
    void SetChecksDaily(bool checks) { Save(Theme, checks); }
    bool IsLight(bool system_light) const { return Theme == MenuTheme_System ? system_light : Theme == MenuTheme_Light; }

private:
    bool m_IsLoaded = false, m_CanSave = false;
    void Save(MenuTheme theme, bool checks);
};
