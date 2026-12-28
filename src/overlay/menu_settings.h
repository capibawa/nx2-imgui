#pragma once

enum class MenuTheme { System, Dark, Light };

struct MenuSettings
{
    MenuTheme Theme = MenuTheme::System;
    bool      ChecksDaily = false;
    const char* Error = nullptr;

    void Load();
    void SetTheme(MenuTheme theme) { Save(theme, ChecksDaily); }
    void SetChecksDaily(bool checks) { Save(Theme, checks); }
    bool IsLight(bool system_light) const { return Theme == MenuTheme::System ? system_light : Theme == MenuTheme::Light; }

private:
    bool m_Loaded = false, m_CanSave = false;
    void Save(MenuTheme theme, bool checks);
};
