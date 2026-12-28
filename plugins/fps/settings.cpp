#include "settings.h"
#include "config.h"

static constexpr struct
{
    const char* Name;
    int Settings::*Value;
    int         Max;
} Fields[] =
{
    { "shown",       &Settings::Shown,       1 },
    { "layout",      &Settings::Layout,      2 },
    { "lows",        &Settings::Lows,        2 },
    { "graph",       &Settings::Graph,       1 },
    { "cpu_load",    &Settings::CpuLoad,     2 },
    { "gpu_load",    &Settings::GpuLoad,     1 },
    { "temperature", &Settings::Temperature, 2 },
    { "battery",     &Settings::Battery,     1 },
    { "corner",      &Settings::Corner,      3 },
    { "text_size",   &Settings::TextSize,    2 },
    { "background",  &Settings::Background,  100 },
};

Settings Settings_Parse(const char* text)
{
    Settings settings;
    Config::Read(text, [&](std::string_view name, std::string_view value)
    {
        for (const auto& field : Fields)
            if (name == field.Name)
                Config::ParseNumber(Config::Trim(value), 0, field.Max, &(settings.*field.Value));
    });
    return settings;
}

std::string Settings_Format(const Settings& settings)
{
    std::string text;
    for (const auto& field : Fields)
        Config::Add(text, field.Name, settings.*field.Value);
    return text;
}
