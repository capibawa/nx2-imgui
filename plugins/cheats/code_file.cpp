#include "code_file.h"
#include "code_format.h"
#include <algorithm>
#include <charconv>
#include <string_view>

static constexpr std::string_view Spaces = " \t\r\v\f";

static void ParseCodes(std::string_view line, CodeCheat* cheat)
{
    while (true)
    {
        line.remove_prefix(std::min(line.find_first_not_of(Spaces), line.size()));
        if (line.empty())
            return;
        const std::string_view text = line.substr(0, line.find_first_of(Spaces));
        line.remove_prefix(text.size());
        u32 word = 0;
        const char* end = text.data() + text.size();
        cheat->IsValid &= text.size() == 8 && std::from_chars(text.data(), end, word, 16).ptr == end;
        cheat->Words.push_back(word);
    }
}

static bool HasOnlyCodes(const std::vector<u32>& words)
{
    size_t position = 0;
    while (position < words.size())
    {
        const u32 length = GetCodeLength(words[position]);
        if (length == 0)
            return false;
        position += length;
    }
    return position == words.size();
}

std::vector<CodeCheat> CodeFile_Parse(const std::string& text)
{
    std::vector<CodeCheat> cheats;
    std::string_view rest = text;
    if (rest.starts_with("\xEF\xBB\xBF"))
        rest.remove_prefix(3);
    while (!rest.empty())
    {
        std::string_view line = rest.substr(0, rest.find('\n'));
        rest.remove_prefix(std::min(line.size() + 1, rest.size()));
        line.remove_prefix(std::min(line.find_first_not_of(Spaces), line.size()));
        if (line.starts_with('[') || line.starts_with('{'))
        {
            const bool is_master = line[0] == '{';
            const size_t end = line.rfind(is_master ? '}' : ']');
            cheats.push_back({ std::string(line.substr(1, end - 1)), {}, is_master, end != line.npos });
            line = line.substr(std::min(end, line.size() - 1) + 1);
        }
        // the start of a file can have any text
        if (!cheats.empty())
            ParseCodes(line, &cheats.back());
    }
    std::erase_if(cheats, [](const CodeCheat& cheat) { return std::all_of(cheat.Words.begin(), cheat.Words.end(), [](u32 word) { return word == 0; }); });
    for (CodeCheat& cheat : cheats)
        cheat.IsValid = cheat.IsValid && HasOnlyCodes(cheat.Words);
    return cheats;
}
