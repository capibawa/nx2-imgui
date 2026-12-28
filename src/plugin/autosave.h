#pragma once
#include "../common/clock.h"
#include "imgui.h"
#include "nx2-imgui/overlay.h"

// a controller can leave a slider active until the menu closes
template<typename T> class AutoSave
{
public:
    bool CanSave = false, Failed = false;

    void Start(const T& settings, bool loaded)
    {
        CanSave = loaded;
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
