#pragma once
#include "server.h"
#include <string_view>

static constexpr int    MaxPort = 65535, MaxIdleMinutes = 60;
static constexpr size_t MaxLoginLength = 63; // of the user name and of the password

struct Settings
{
    bool           StartsAtBoot = false;
    ServerSettings Server = { .User = "switch" };

    bool operator==(const Settings&) const = default;
};

// returns the name of the first wrong setting, or an empty one
std::string_view Settings_Parse(const char* text, Settings& settings);
std::string Settings_Format(const Settings& settings);
// false if it isn't a port, and out stays as it was
bool        Settings_ParsePort(std::string_view text, int* out);
