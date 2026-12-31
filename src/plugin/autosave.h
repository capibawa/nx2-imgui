#pragma once
#include "../common/clock.h"
#include "imgui.h"
#include "nx2-imgui/overlay.h"
#include <string>

// saves settings after they changed. not while a finger moves a slider, but a controller can keep one active for long,
// so it doesn't wait for more than half a second without a change
template<typename T> class AutoSave
{
public:
    std::string LoadError;
    bool        Failed = false;

    // of the plugin
    explicit AutoSave(const char* name) : m_Name(name) {}

    bool CanSave() const { return LoadError.empty(); }

    // for Theme::FooterHint(), or empty
    std::string GetError() const
    {
        return Failed ? "Can't save settings. See\n/logs/" + std::string(m_Name) + ".log" : LoadError;
    }

    template<size_t N> void Load(T& settings)
    {
        char text[N];
        const bool loaded = Overlay_LoadSettings(text, sizeof(text));
        const auto invalid = Settings_Parse(loaded ? text : "", settings);
        LoadError.clear();
        if (!loaded)
            LoadError = "Can't read config.ini.";
        else if (!invalid.empty())
        {
            LoadError = "Invalid '" + std::string(invalid) + "' in config.ini.";
            Overlay_Log("%s", LoadError.c_str());
        }
        if (!CanSave())
            LoadError += "\nChanges won't be saved.";
        Failed = false;
        m_Attempted = settings;
    }

    void Update(const T& settings, const T& before)
    {
        if (settings != before)
            m_ChangedAt = NowMs();
        if (settings != m_Attempted && (!ImGui::IsAnyItemActive() || NowMs() - m_ChangedAt >= 500))
            Save(settings);
    }

    // if it fails, tries again after the next change or when the menu closes, and not in each frame
    void Save(const T& settings)
    {
        if (!CanSave() || (!Failed && settings == m_Attempted))
            return;
        Failed = !Overlay_SaveSettings(Settings_Format(settings).c_str());
        m_Attempted = settings;
    }

private:
    const char* m_Name;
    T           m_Attempted;
    u64         m_ChangedAt = 0;
};
