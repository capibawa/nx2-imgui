#include "release.h"
#include "inflate.h"
#include <array>
#include <charconv>
#include <string.h>
#include <string_view>

static constexpr size_t MaxFileSize = 0x1000000, MaxSummarySize = 300;

// ---- github's answer

// a quote inside of a text has a \ before it, so this only finds real keys. returns where the value starts
static size_t FindValue(std::string_view json, const char* key)
{
    const std::string name = '"' + std::string(key) + '"';
    for (size_t at = json.find(name); at != json.npos; at = json.find(name, at + 1))
    {
        const size_t colon = json.find_first_not_of(" \t\r\n", at + name.size());
        if (colon != std::string::npos && json[colon] == ':')
            return json.find_first_not_of(" \t\r\n", colon + 1);
    }
    return std::string::npos;
}

static void AddCharacter(std::string& out, unsigned c)
{
    if (c < 0x80)
        out += (char)c;
    else if (c < 0x800)
        out += { (char)(0xC0 | c >> 6), (char)(0x80 | (c & 0x3F)) };
    else if (c < 0xD800 || c > 0xDFFF) // imgui has no letters for the pairs
        out += { (char)(0xE0 | c >> 12), (char)(0x80 | (c >> 6 & 0x3F)), (char)(0x80 | (c & 0x3F)) };
}

static std::string GetText(std::string_view json, const char* key)
{
    std::string text;
    size_t at = FindValue(json, key);
    if (at == json.npos || json[at] != '"')
        return text;
    for (at++; at < json.size() && json[at] != '"'; at++)
    {
        if (json[at] != '\\')
        {
            text += json[at];
            continue;
        }
        if (++at == json.size())
            break;
        switch (json[at])
        {
        case 'n': text += '\n'; break;
        case 't': text += ' '; break;
        case 'r': case 'b': case 'f': break;
        case 'u':
        {
            if (json.size() - at <= 4)
                return {};
            const char* hex = json.data() + at + 1;
            unsigned code;
            const auto parsed = std::from_chars(hex, hex + 4, code, 16);
            if (parsed.ec != std::errc{} || parsed.ptr != hex + 4 || !code)
                return {};
            AddCharacter(text, code);
            at += 4;
            break;
        }
        default: text += json[at];
        }
    }
    if (at == json.size())
        return {};
    return text;
}

// keep the size, url and digest in the same object even if github reorders the fields
static std::string_view FindAsset(std::string_view json, const std::string& name)
{
    size_t at = FindValue(json, "assets");
    if (at == json.npos || json[at] != '[')
        return {};
    size_t start = 0, depth = 0;
    bool quoted = false;
    for (++at; at < json.size(); ++at)
    {
        const char c = json[at];
        if (c == '"')
            quoted = !quoted;
        else if (quoted)
            at += c == '\\';
        else if (c == ']' && !depth)
            break;
        else if (c == '{' && depth++ == 0)
            start = at;
        else if (c == '}' && depth && --depth == 0)
        {
            const auto asset = json.substr(start, at + 1 - start);
            if (GetText(asset, "name") == name)
                return asset;
        }
    }
    return {};
}

static bool ParseHash(const std::string& text, u8 (&out)[32])
{
    static constexpr char type[] = "sha256:";
    if (text.size() != strlen(type) + 2 * sizeof(out) || !text.starts_with(type))
        return false;
    const char* hex = text.data() + strlen(type);
    for (u8& byte : out)
    {
        if (std::from_chars(hex, hex + 2, byte, 16).ptr != hex + 2)
            return false;
        hex += 2;
    }
    return true;
}

// the notes are written so that it has no markdown, but it could be bold
static std::string GetFirstParagraph(const std::string& notes)
{
    std::string text;
    for (const char c : std::string_view(notes).substr(0, notes.find("\n\n")))
    {
        if (c != '*' && c != '`')
            text += c == '\n' ? ' ' : c;
        if (text.size() <= MaxSummarySize)
            continue;
        // a paragraph without spaces can end inside a utf-8 character
        size_t end = text.rfind(' ');
        if (end == std::string::npos)
        {
            end = MaxSummarySize;
            while (end && (text[end] & 0xC0) == 0x80)
                --end;
        }
        return text.substr(0, end) + "...";
    }
    return text;
}

using Version = std::array<unsigned, 3>;

static bool ParseVersion(std::string_view text, Version& out)
{
    const char* at = text.data(), *end = at + text.size();
    for (size_t i = 0; i < out.size(); i++)
    {
        if (i && (at == end || *at++ != '.'))
            return false;
        const auto number = std::from_chars(at, end, out[i]);
        if (number.ec != std::errc{})
            return false;
        at = number.ptr;
    }
    return at == end;
}

bool Release_IsNewer(const std::string& version, const std::string& other)
{
    Version a, b;
    return ParseVersion(version, a) && ParseVersion(other, b) && a > b;
}

bool Release_Parse(const std::string& json, Release* out)
{
    const std::string tag = GetText(json, "tag_name");
    Version numbers;
    if (!tag.starts_with('v') || !ParseVersion(std::string_view(tag).substr(1), numbers))
        return false;
    out->Version = tag.substr(1);
    out->Summary = GetFirstParagraph(GetText(json, "body"));
    const std::string_view asset = FindAsset(json, "nx2-imgui-" + tag + ".zip");
    out->Url = GetText(asset, "browser_download_url");
    const size_t size = FindValue(asset, "size");
    if (size == std::string::npos || !out->Url.starts_with("https://"))
        return false;
    const char* end = asset.data() + asset.size();
    const auto parsed = std::from_chars(asset.data() + size, end, out->Size);
    if (parsed.ec != std::errc{} || !out->Size || parsed.ptr == end || !strchr(",} \r\n\t", *parsed.ptr))
        return false;
    return ParseHash(GetText(asset, "digest"), out->Hash);
}

// ---- zip, see https://pkware.cachefly.net/webdocs/casestudies/APPNOTE.TXT

static u32 Read(const u8* data, int size)
{
    u32 value = 0;
    for (int i = 0; i < size; i++)
        value |= (u32)data[i] << 8 * i;
    return value;
}

bool Zip_Read(const std::string& zip, std::vector<ZipFile>* out)
{
    static constexpr size_t end_size = 22, entry_size = 46, local_size = 30;
    static const std::string end_mark("PK\5\6", 4);
    const u8* data = (const u8*)zip.data();
    out->clear();
    const size_t end = zip.rfind(end_mark);
    if (end == std::string::npos || zip.size() - end < end_size)
        return false;
    const u32 count = Read(data + end + 10, 2);
    size_t at = Read(data + end + 16, 4);
    for (u32 i = 0; i < count; i++)
    {
        if (at > end || end - at < entry_size || Read(data + at, 4) != 0x02014b50)
            return false;
        const u32 method = Read(data + at + 10, 2), packed_size = Read(data + at + 20, 4), size = Read(data + at + 24, 4), name_size = Read(data + at + 28, 2);
        const size_t local = Read(data + at + 42, 4);
        if (end - at - entry_size < name_size || local > end || end - local < local_size)
            return false;
        // the sizes of its name and extra data can be others there
        const size_t start = local + local_size + Read(data + local + 26, 2) + Read(data + local + 28, 2);
        if (start > end || end - start < packed_size || (method != 0 && method != 8) || (method == 0 && size != packed_size) || size > MaxFileSize)
            return false;
        out->push_back({ zip.substr(at + entry_size, name_size), data + start, packed_size, size, method == 8 });
        at += entry_size + name_size + Read(data + at + 30, 2) + Read(data + at + 32, 2);
    }
    return true;
}

bool Zip_Unpack(const ZipFile& file, std::string* out)
{
    if (!file.IsPacked)
    {
        out->assign((const char*)file.Data, file.Size);
        return true;
    }
    out->resize(file.Size);
    return Inflate(file.Data, file.PackedSize, (u8*)out->data(), file.Size) == file.Size;
}
