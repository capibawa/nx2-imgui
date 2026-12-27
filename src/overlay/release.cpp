#include "release.h"
#include "inflate.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr size_t MaxFileSize = 0x1000000, MaxSummarySize = 300;

// ---- github's answer

// a quote inside of a text has a \ before it, so this only finds real keys. returns where the value starts
static size_t FindValue(const std::string& json, const char* key, size_t start)
{
    const std::string name = '"' + std::string(key) + '"';
    for (size_t at = json.find(name, start); at != std::string::npos; at = json.find(name, at + 1))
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

static std::string GetText(const std::string& json, const char* key, size_t start = 0)
{
    std::string text;
    size_t at = FindValue(json, key, start);
    if (at == std::string::npos || json[at] != '"')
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
            AddCharacter(text, strtoul(json.substr(at + 1, 4).c_str(), nullptr, 16));
            at += 4;
            break;
        default: text += json[at];
        }
    }
    return text;
}

static bool ParseHash(const std::string& text, u8 (&out)[32])
{
    static constexpr char type[] = "sha256:";
    if (text.size() != strlen(type) + 2 * sizeof(out) || text.compare(0, strlen(type), type) != 0)
        return false;
    for (size_t i = 0; i < sizeof(out); i++)
        if (sscanf(&text[strlen(type) + 2 * i], "%2hhx", &out[i]) != 1)
            return false;
    return true;
}

// the notes are written so that it has no markdown, but it could be bold
static std::string GetFirstParagraph(const std::string& notes)
{
    std::string text;
    for (const char c : notes.substr(0, notes.find("\n\n")))
        if (c != '*' && c != '`')
            text += c == '\n' ? ' ' : c;
    // or it doesn't fit on the screen
    if (text.size() > MaxSummarySize)
        text = text.substr(0, text.rfind(' ', MaxSummarySize)) + "...";
    return text;
}

static bool ParseVersion(const std::string& text, int (&out)[3])
{
    int end = 0;
    return sscanf(text.c_str(), "%d.%d.%d%n", &out[0], &out[1], &out[2], &end) == 3 && end == (int)text.size();
}

bool Release_IsNewer(const std::string& version, const std::string& other)
{
    int a[3], b[3];
    if (!ParseVersion(version, a) || !ParseVersion(other, b))
        return false;
    for (int i = 0; i < 3; i++)
        if (a[i] != b[i])
            return a[i] > b[i];
    return false;
}

bool Release_Parse(const std::string& json, Release* out)
{
    const std::string tag = GetText(json, "tag_name");
    int numbers[3];
    if (tag[0] != 'v' || !ParseVersion(tag.substr(1), numbers))
        return false;
    out->Version = tag.substr(1);
    out->Summary = GetFirstParagraph(GetText(json, "body"));
    // the values of a file follow its name
    const std::string name = "nx2-imgui-" + tag + ".zip";
    size_t at = FindValue(json, "assets", 0);
    for (bool found = false; !found && at != std::string::npos;)
    {
        found = GetText(json, "name", at) == name;
        at = FindValue(json, "name", at);
    }
    if (at == std::string::npos)
        return false;
    out->Url = GetText(json, "browser_download_url", at);
    const size_t size = FindValue(json, "size", at);
    out->Size = size != std::string::npos ? strtoul(&json[size], nullptr, 10) : 0;
    return out->Size != 0 && !out->Url.empty() && ParseHash(GetText(json, "digest", at), out->Hash);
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
