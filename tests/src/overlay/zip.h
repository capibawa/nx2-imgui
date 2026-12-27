// packs files like the ones in a release
#pragma once
#include <string>
#include <switch.h>
#include <vector>

struct PackedFile
{
    std::string Name, Data; // the data as it is in the zip
    size_t      Size;       // unpacked
    bool        IsPacked;
};

static PackedFile Store(const char* name, const std::string& data) { return { name, data, data.size(), false }; }

static void AddNumber(std::string& out, u32 value, int size)
{
    for (int i = 0; i < size; i++)
        out += (char)(value >> 8 * i);
}

static std::string MakeZip(const std::vector<PackedFile>& files)
{
    std::string zip, list;
    for (const PackedFile& file : files)
    {
        std::string info;
        AddNumber(info, 20, 2);
        AddNumber(info, 0, 2);
        AddNumber(info, file.IsPacked ? 8 : 0, 2);
        info.append(8, 0); // the date, and a checksum
        AddNumber(info, file.Data.size(), 4);
        AddNumber(info, file.Size, 4);
        AddNumber(info, file.Name.size(), 2);
        list += "PK\1\2";
        AddNumber(list, 20, 2);
        list += info;
        list.append(12, 0);
        AddNumber(list, zip.size(), 4);
        list += file.Name;
        // the extra data is only here
        zip += "PK\3\4" + info;
        AddNumber(zip, 3, 2);
        zip += file.Name + "abc" + file.Data;
    }
    std::string end = "PK\5\6";
    AddNumber(end, 0, 4);
    AddNumber(end, files.size(), 2);
    AddNumber(end, files.size(), 2);
    AddNumber(end, list.size(), 4);
    AddNumber(end, zip.size(), 4);
    AddNumber(end, 0, 2);
    return zip + list + end;
}
