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

// calls field for each line. returns the first name it refused, or an empty one. not the value, that can be a password
template<typename F> std::string_view Read(const char* text, F&& field)
{
    std::string_view invalid;
    while (*text)
    {
        const std::string_view line(text, strcspn(text, "\r\n"));
        const size_t end = line.find('=');
        const std::string_view name = Trim(line.substr(0, end));
        // not trimmed, and it can have a = too, as in a password
        const std::string_view value = end == line.npos ? "" : line.substr(end + 1);
        if (!field(name, value) && invalid.empty())
            invalid = name;
        text += line.size();
        text += strspn(text, "\r\n");
    }
    return invalid;
}

// nothing else can be in the text. leaves out as it is if it fails
template<typename T> bool ParseWhole(std::string_view text, T* out, int base = 10)
{
    T value;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
        return false;
    *out = value;
    return true;
}

template<typename T> bool ParseNumber(std::string_view text, unsigned min, unsigned max, T* out)
{
    if (text.starts_with('+'))
        text.remove_prefix(1);
    unsigned value;
    if (!ParseWhole(text, &value) || value < min || value > max)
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
