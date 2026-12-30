#pragma once
#include "config.h"

// not the speed, or the next game would start with it
struct Settings
{
    int Shown        = 1;
    int ChangeFrames = 1;

    bool operator==(const Settings&) const = default;
};

// returns the name of the first wrong setting, or an empty one
inline std::string_view Settings_Parse(const char* text, Settings& settings)
{
    settings = {};
    return Config::Read(text, [&](std::string_view name, std::string_view value)
    {
        int* field = name == "shown" ? &settings.Shown : name == "change_frames" ? &settings.ChangeFrames : nullptr;
        return field == nullptr || Config::ParseNumber(Config::Trim(value), 0, 1, field);
    });
}

inline std::string Settings_Format(const Settings& settings)
{
    std::string text;
    Config::Add(text, "shown", settings.Shown);
    Config::Add(text, "change_frames", settings.ChangeFrames);
    return text;
}
