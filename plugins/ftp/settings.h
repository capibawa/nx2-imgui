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

// what's missing or wrong gets the default. there is none for the password, it's empty then
Settings    Settings_Parse(const char* text);
std::string Settings_Format(const Settings& settings);
// false if any part of the text is wrong, then out stays what it was
bool        Settings_ParsePort(std::string_view text, int* out);
