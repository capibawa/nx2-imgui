#include "settings.h"
#include <stdlib.h>
#include <string.h>

static std::string Trim(const std::string& text)
{
    const size_t start = text.find_first_not_of(" \t");
    return start == std::string::npos ? "" : text.substr(start, text.find_last_not_of(" \t") - start + 1);
}

static void ParseNumber(const std::string& text, int min, int max, int* out)
{
    char* end;
    const long value = strtol(text.c_str(), &end, 10);
    if (end != text.c_str() && *end == 0 && value >= min && value <= max)
        *out = value;
}

static void ParseSwitch(const std::string& text, bool* out)
{
    int value = *out;
    ParseNumber(text, 0, 1, &value);
    *out = value;
}

static void ParseLogin(const std::string& text, std::string* out)
{
    if (!text.empty() && text.size() <= MaxLoginLength)
        *out = text;
}

// a password can start and end with spaces, but one always comes after the =
static void ParseLine(const std::string& name, const std::string& text, Settings* out)
{
    const std::string value = Trim(text), login = text.starts_with(' ') ? text.substr(1) : text;
    ServerSettings& server = out->Server;
    if (name == "at_boot")
        ParseSwitch(value, &out->StartsAtBoot);
    else if (name == "port")
        ParseNumber(value, 1, MaxPort, &server.Port);
    else if (name == "login")
        ParseSwitch(value, &server.NeedsLogin);
    else if (name == "user")
        ParseLogin(login, &server.User);
    else if (name == "password")
        ParseLogin(login, &server.Password);
    else if (name == "read_only")
        ParseSwitch(value, &server.IsReadOnly);
    else if (name == "folder" && value.starts_with('/'))
        server.Folder = value;
    else if (name == "connections")
        ParseNumber(value, 1, MaxServerClients, &server.MaxClients);
    else if (name == "idle_minutes")
        ParseNumber(value, 0, MaxIdleMinutes, &server.IdleMinutes);
}

Settings Settings_Parse(const char* text)
{
    Settings settings;
    while (*text != 0)
    {
        const std::string line(text, strcspn(text, "\r\n"));
        if (const size_t end = line.find('='); end != std::string::npos)
            ParseLine(Trim(line.substr(0, end)), line.substr(end + 1), &settings);
        text += line.size();
        text += strspn(text, "\r\n");
    }
    return settings;
}

std::string Settings_Format(const Settings& settings)
{
    const ServerSettings& server = settings.Server;
    std::string text;
    const auto add = [&](const char* name, const std::string& value) { text += std::string(name) + " = " + value + '\n'; };
    add("at_boot", std::to_string(settings.StartsAtBoot));
    add("port", std::to_string(server.Port));
    add("login", std::to_string(server.NeedsLogin));
    add("user", server.User);
    add("password", server.Password);
    add("read_only", std::to_string(server.IsReadOnly));
    add("folder", server.Folder);
    add("connections", std::to_string(server.MaxClients));
    add("idle_minutes", std::to_string(server.IdleMinutes));
    return text;
}
