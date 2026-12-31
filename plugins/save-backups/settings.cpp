#include "settings.h"
#include "config.h"
#include "game_id.h"
#include "saves.h"
#include <algorithm>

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
            if (!Config::ParseWhole(value, &id, 16))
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
        Config::Add(text, "leave_out", GetIdText(id));
    return text;
}
