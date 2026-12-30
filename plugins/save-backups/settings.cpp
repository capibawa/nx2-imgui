#include "settings.h"
#include "config.h"
#include "saves.h"
#include <algorithm>
#include <stdio.h>

bool Settings::IsLeftOut(u64 id) const
{
    return std::any_of(LeftOut.begin(), LeftOut.end(), [&](u64 other) { return IsSameGame(id, other); });
}

void Settings::SetLeftOut(u64 id, bool is_left_out)
{
    std::erase_if(LeftOut, [&](u64 other) { return IsSameGame(id, other); });
    if (is_left_out)
        LeftOut.push_back(id);
}

std::string_view Settings_Parse(const char* text, Settings& settings)
{
    settings = {};
    return Config::Read(text, [&](std::string_view name, std::string_view raw)
    {
        const std::string_view value = Config::Trim(raw);
        if (name == "on_close")
            return Config::ParseNumber(value, 0, 1, &settings.BacksUp);
        if (name == "count")
            return Config::ParseNumber(value, 0, MaxBackupCount, &settings.Count);
        if (name == "show")
            return Config::ParseNumber(value, 0, 1, &settings.ShowsMessages);
        if (name == "leave_out") // one line for each game
        {
            u64 id = 0;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), id, 16);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
                return false;
            settings.LeftOut.push_back(id);
        }
        return true;
    });
}

std::string Settings_Format(const Settings& settings)
{
    std::string text;
    Config::Add(text, "on_close", settings.BacksUp);
    Config::Add(text, "count", settings.Count);
    Config::Add(text, "show", settings.ShowsMessages);
    for (const u64 id : settings.LeftOut)
    {
        char hex[17];
        snprintf(hex, sizeof(hex), "%016lx", (unsigned long)id);
        Config::Add(text, "leave_out", hex);
    }
    return text;
}
