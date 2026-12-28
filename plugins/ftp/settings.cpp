#include "settings.h"
#include "config.h"

bool Settings_ParsePort(std::string_view text, int* out) { return Config::ParseNumber(text, 1, MaxPort, out); }

static bool ParseLogin(std::string_view text, std::string* out)
{
    // only the space after the =, a password can start with one too
    if (text.starts_with(' '))
        text.remove_prefix(1);
    if (text.empty() || text.size() > MaxLoginLength)
        return false;
    *out = text;
    return true;
}

std::string_view Settings_Parse(const char* text, Settings& settings)
{
    settings = {};
    ServerSettings& server = settings.Server;
    return Config::Read(text, [&](std::string_view name, std::string_view raw)
    {
        const std::string_view value = Config::Trim(raw);
        if (name == "at_boot")
            return Config::ParseNumber(value, 0, 1, &settings.StartsAtBoot);
        if (name == "port")
            return Settings_ParsePort(value, &server.Port);
        if (name == "login")
            return Config::ParseNumber(value, 0, 1, &server.NeedsLogin);
        if (name == "user" || name == "password")
            return ParseLogin(raw, name == "user" ? &server.User : &server.Password);
        if (name == "read_only")
            return Config::ParseNumber(value, 0, 1, &server.IsReadOnly);
        if (name == "idle_minutes")
            return Config::ParseNumber(value, 0, MaxIdleMinutes, &server.IdleMinutes);
        if (name == "folder")
        {
            // not the default, that would share the whole sd card
            server.Folder = value.starts_with('/') ? value : "";
            return !server.Folder.empty();
        }
        return true;
    });
}

std::string Settings_Format(const Settings& settings)
{
    const ServerSettings& server = settings.Server;
    std::string text;
    Config::Add(text, "at_boot", settings.StartsAtBoot);
    Config::Add(text, "port", server.Port);
    Config::Add(text, "login", server.NeedsLogin);
    Config::Add(text, "user", server.User);
    Config::Add(text, "password", server.Password);
    Config::Add(text, "read_only", server.IsReadOnly);
    Config::Add(text, "folder", server.Folder);
    Config::Add(text, "idle_minutes", server.IdleMinutes);
    return text;
}
