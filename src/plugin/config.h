#pragma once
#include <charconv>
#include <string.h>
#include <string>
#include <string_view>

namespace Config
{
inline std::string_view Trim(std::string_view text)
{
    const size_t start = text.find_first_not_of(" \t");
    return start == text.npos ? "" : text.substr(start, text.find_last_not_of(" \t") - start + 1);
}

// a login can contain spaces and more than one '='
template<typename F> void Read(const char* text, F&& field)
{
    while (*text)
    {
        const std::string_view line(text, strcspn(text, "\r\n"));
        if (const size_t end = line.find('='); end != line.npos)
            field(Trim(line.substr(0, end)), line.substr(end + 1));
        text += line.size();
        text += strspn(text, "\r\n");
    }
}

template<typename T> bool ParseNumber(std::string_view text, unsigned min, unsigned max, T* out)
{
    if (text.starts_with('+'))
        text.remove_prefix(1);
    unsigned value;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || value < min || value > max)
        return false;
    *out = value;
    return true;
}

inline void Add(std::string& text, std::string_view name, std::string_view value)
{
    text.append(name).append(" = ").append(value).push_back('\n');
}

inline void Add(std::string& text, std::string_view name, int value) { Add(text, name, std::to_string(value)); }
}
