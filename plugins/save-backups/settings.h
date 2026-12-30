#pragma once
#include <string>
#include <string_view>
#include <switch.h>
#include <vector>

static constexpr int MaxBackupCount = 999;

struct Settings
{
    bool             BacksUp = true;       // when a game is closed
    int              Count = 20;           // of each save, or 0 for all
    bool             ShowsMessages = true; // when a backup is done
    std::vector<u64> LeftOut;              // games that aren't backed up by themselves

    bool IsLeftOut(u64 id) const;
    void SetLeftOut(u64 id, bool is_left_out);
    bool operator==(const Settings&) const = default;
};

// returns the name of the first wrong setting, or an empty one
std::string_view Settings_Parse(const char* text, Settings& settings);
std::string Settings_Format(const Settings& settings);
