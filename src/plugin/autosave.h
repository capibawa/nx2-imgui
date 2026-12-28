#pragma once
#include "../common/clock.h"
#include "imgui.h"
#include "nx2-imgui/overlay.h"

// a controller can leave a slider active until the menu closes
template<typename T> class AutoSave
{
public:
    bool CanSave = false, Failed = false;

    template<size_t N> void Load(T& settings)
    {
        char text[N];
        const bool loaded = Overlay_LoadSettings(text, sizeof(text));
        const auto invalid = Settings_Parse(loaded ? text : "", settings);
        if (!invalid.empty())
            Overlay_Log("invalid %.*s in config.ini, changes won't be saved", (int)invalid.size(), invalid.data());
        CanSave = loaded && invalid.empty();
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
        if (!CanSave || (!Failed && settings == m_Attempted))
            return;
        Failed = !Overlay_SaveSettings(Settings_Format(settings).c_str());
        m_Attempted = settings;
    }

private:
    T   m_Attempted;
    u64 m_ChangedAt = 0;
};
