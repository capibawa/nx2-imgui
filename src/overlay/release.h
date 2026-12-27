// what github says about our newest release, and the files in its zip
#pragma once
#include <string>
#include <switch.h>
#include <vector>

struct Release
{
    std::string Version; // like 1.2.0, without the v of the tag
    std::string Summary; // the first paragraph of the release notes
    std::string Url;     // of the zip
    size_t      Size;
    u8          Hash[32]; // sha-256
};

// false if the answer has no version, or no zip of ours
bool Release_Parse(const std::string& json, Release* out);
// than the other one. false if one of them isn't a version
bool Release_IsNewer(const std::string& version, const std::string& other);

struct ZipFile
{
    std::string Name;
    const u8*   Data; // in the zip
    size_t      PackedSize, Size;
    bool        IsPacked;
};

// false if it's broken
bool Zip_Read(const std::string& zip, std::vector<ZipFile>* out);
bool Zip_Unpack(const ZipFile& file, std::string* out);
