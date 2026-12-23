#include "settings.h"
#include <stdio.h>
#include <string.h>

static constexpr struct
{
    const char* Name;
    int Settings::*Value;
    int         Max;
} Fields[] =
{
    { "shown",      &Settings::Shown,      1 },
    { "corner",     &Settings::Corner,     3 },
    { "text_size",  &Settings::TextSize,   2 },
    { "background", &Settings::Background, 100 },
    { "frame_time", &Settings::FrameTime,  1 },
    { "graph",      &Settings::Graph,      1 },
    { "cpu_load",   &Settings::CpuLoad,    1 },
};

Settings Settings_Parse(const char* text)
{
    Settings settings;
    while (text != nullptr)
    {
        char name[16];
        int value;
        if (sscanf(text, "%15[a-z_] = %d", name, &value) == 2)
            for (const auto& field : Fields)
                if (strcmp(name, field.Name) == 0 && value >= 0 && value <= field.Max)
                    settings.*field.Value = value;
        text = strchr(text, '\n');
        text += text != nullptr;
    }
    return settings;
}

void Settings_Format(const Settings& settings, char* out, size_t size)
{
    size_t length = 0;
    for (const auto& field : Fields)
        if (length < size)
            length += snprintf(out + length, size - length, "%s = %d\n", field.Name, settings.*field.Value);
}
