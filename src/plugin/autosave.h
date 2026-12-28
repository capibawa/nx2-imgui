#pragma once
#include "../common/clock.h"
#include "imgui.h"
#include "nx2-imgui/overlay.h"
#include <string>

// a controller can leave a slider active until the menu closes
template<typename T> class AutoSave
{
public:
    std::string LoadError;
    bool        Failed = false;

    bool CanSave() const { return LoadError.empty(); }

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

    // retry on the next edit or close, not every frame
    void Save(const T& settings)
    {
        if (!CanSave() || (!Failed && settings == m_Attempted))
            return;
        Failed = !Overlay_SaveSettings(Settings_Format(settings).c_str());
        m_Attempted = settings;
    }

private:
    T   m_Attempted;
    u64 m_ChangedAt = 0;
};
