#pragma once
#include "config.h"
#include "speed_link.h"
#include <map>

// not the speed, or the next game would start with it
struct Settings
{
    int Shown        = 1;
    int ChangeFrames = 1;
    // of each game that doesn't have its own
    std::map<u64, FrameRate> FrameRates;

    FrameRate GetFrameRate(u64 program_id) const
    {
        const auto found = FrameRates.find(program_id);
        return found != FrameRates.end() ? found->second : FrameRate_Own;
    }
    void SetFrameRate(u64 program_id, FrameRate rate)
    {
        if (rate == FrameRate_Own)
            FrameRates.erase(program_id);
        else
            FrameRates[program_id] = rate;
    }

    bool operator==(const Settings&) const = default;
};

// in the file, like frame_rate_0100000000010000 = 60
static constexpr std::string_view FrameRatePrefix = "frame_rate_", FrameRateValues[] = { "", "30", "60", "120", "uncapped" };

inline bool Settings_ParseFrameRate(std::string_view id, std::string_view value, Settings& settings)
{
    u64 program_id;
    const auto parsed = std::from_chars(id.data(), id.data() + id.size(), program_id, 16);
    if (id.size() != 16 || parsed.ec != std::errc{} || parsed.ptr != id.data() + id.size())
        return false;
    for (u32 rate = FrameRate_30; rate <= FrameRate_Uncapped; rate++)
        if (value == FrameRateValues[rate])
        {
            settings.SetFrameRate(program_id, (FrameRate)rate);
            return true;
        }
    return false;
}

// returns the name of the first wrong setting, or an empty one
inline std::string_view Settings_Parse(const char* text, Settings& settings)
{
    settings = {};
    return Config::Read(text, [&](std::string_view name, std::string_view value)
    {
        if (name.starts_with(FrameRatePrefix))
            return Settings_ParseFrameRate(name.substr(FrameRatePrefix.size()), Config::Trim(value), settings);
        int* field = name == "shown" ? &settings.Shown : name == "change_frames" ? &settings.ChangeFrames : nullptr;
        return field == nullptr || Config::ParseNumber(Config::Trim(value), 0, 1, field);
    });
}

inline std::string Settings_Format(const Settings& settings)
{
    std::string text;
    Config::Add(text, "shown", settings.Shown);
    Config::Add(text, "change_frames", settings.ChangeFrames);
    for (const auto& [program_id, rate] : settings.FrameRates)
    {
        char name[32];
        snprintf(name, sizeof(name), "%s%016lx", FrameRatePrefix.data(), (unsigned long)program_id);
        Config::Add(text, name, FrameRateValues[rate]);
    }
    return text;
}
