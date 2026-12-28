#include "settings.h"
#include "config.h"

bool Settings_ParsePort(std::string_view text, int* out) { return Config::ParseNumber(text, 1, MaxPort, out); }

static void ParseLogin(std::string_view text, std::string* out)
{
    // only the first space belongs to the separator
    if (text.starts_with(' '))
        text.remove_prefix(1);
    if (!text.empty() && text.size() <= MaxLoginLength)
        *out = text;
}

Settings Settings_Parse(const char* text)
{
    Settings settings;
    ServerSettings& server = settings.Server;
    Config::Read(text, [&](std::string_view name, std::string_view raw)
    {
        const std::string_view value = Config::Trim(raw);
        if (name == "at_boot")
            Config::ParseNumber(value, 0, 1, &settings.StartsAtBoot);
        else if (name == "port")
            Settings_ParsePort(value, &server.Port);
        else if (name == "login")
            Config::ParseNumber(value, 0, 1, &server.NeedsLogin);
        else if (name == "user" || name == "password")
            ParseLogin(raw, name == "user" ? &server.User : &server.Password);
        else if (name == "read_only")
            Config::ParseNumber(value, 0, 1, &server.IsReadOnly);
        else if (name == "folder" && value.starts_with('/'))
            server.Folder = value;
        else if (name == "idle_minutes")
            Config::ParseNumber(value, 0, MaxIdleMinutes, &server.IdleMinutes);
    });
    return settings;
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
