// reads what github says about a release, and its zip

#include "../../check.h"
#include "release.h"
#include "zip.h"
#include <string.h>

static const std::string Hash = "00112233445566778899aabbccddeeff00112233445566778899AABBCCDDEE0f";

static std::string MakeAsset(const std::string& name, const std::string& digest)
{
    return R"({"url":"https://api/1","name":")" + name + R"(","label":null,"uploader":{"login":"someone"},"size": 1234,"digest":)" + digest +
           R"(,"browser_download_url":"https://host/)" + name + R"("})";
}

static std::string MakeAnswer(const std::string& tag, const std::string& assets, const std::string& body)
{
    return R"({"url":"https://api/2","tag_name":")" + tag + R"(","name":"a \"tag_name\": \"v9.9.9\"","assets":[)" + assets + R"(],"body":")" + body + "\"}";
}

static const std::string Good = MakeAsset("other.zip", "null") + "," + MakeAsset("nx2-imgui-v1.12.3.zip", "\"sha256:" + Hash + "\"");

static std::string GetSummary(const std::string& body)
{
    Release release;
    return Release_Parse(MakeAnswer("v1.12.3", Good, body), &release) ? release.Summary : "wrong";
}

static bool Parses(const std::string& answer)
{
    Release release;
    return Release_Parse(answer, &release);
}

static void TestAnswer()
{
    Release release = {};
    const std::string answer = MakeAnswer("v1.12.3", Good, "New.");
    Check(Release_Parse(answer, &release) && release.Version == "1.12.3", "it finds the version");
    Check(release.Url == "https://host/nx2-imgui-v1.12.3.zip" && release.Size == 1234 && release.Hash[1] == 0x11 && release.Hash[31] == 0x0F, "and our zip, also after other files");

    Check(GetSummary("It's **new** and\\r\\nuses `less`.\\r\\n\\r\\n## More\\r\\n- one") == "It's new and uses less.", "what's new is the first paragraph, without markdown");
    Check(GetSummary("\\\"\\u00e9\\u20ac\\ud83d\\ude00\\\\\\/\\t.") == "\"\u00e9\u20ac\\/ .", "with all letters that imgui can show");
    std::string words;
    for (int i = 0; i < 100; i++)
        words += "word ";
    const std::string cut = GetSummary(words);
    Check(cut.size() > 280 && cut.size() <= 303 && cut.ends_with(" word..."), "a long one is cut off after a word, so that it fits on the screen");
    const std::string long_word(299, 'a');
    Check(GetSummary(long_word + "ééé") == long_word + "...", "notes without spaces still fit and end on a complete character");
    Check(GetSummary("").empty(), "it can be empty");

    Check(!Parses(MakeAnswer("nightly", Good, "")) && !Parses(MakeAnswer("v1.12", Good, "")) && !Parses(MakeAnswer("v1.12.3-rc1", Good, "")), "a tag that isn't a version is refused");
    Check(!Parses(MakeAnswer("v1.12.4", Good, "")) && !Parses(MakeAnswer("v1.12.3", "", "")), "and a release without our zip");
    const std::string name = "nx2-imgui-v1.12.3.zip";
    const std::string reordered = R"({"label":"a \"}\"","size":1234,"digest":"sha256:)" + Hash + R"(","browser_download_url":"https://host/zip","name":")" + name + R"("})";
    Check(Parses(MakeAnswer("v1.12.3", reordered, "")), "the asset name can come last, even with braces in the label");
    const std::string missing = R"({"name":"nx2-imgui-v1.12.3.zip","size":1234},)" + std::string(reordered).replace(reordered.find(name), name.size(), "other.zip");
    Check(!Parses(MakeAnswer("v1.12.3", missing, "")), "a different file's URL and hash can't fill in missing values");
    Check(!Parses(MakeAnswer("v1.12.3", std::string(reordered).replace(reordered.find("https"), 5, "http"), "")), "the download URL must use HTTPS");
    Check(!Parses(MakeAnswer("v1.12.3", MakeAsset(name, "\"sha256:" + std::string(63, '0') + "x\""), "")), "each byte of the hash needs two hex digits");
    Check(!Parses(MakeAnswer("v1.12.3", std::string(Good).replace(Good.rfind("1234"), 4, "1234.5"), "")), "a download size has to be a whole number");
    Check(!Parses(MakeAnswer("v1.12.3", MakeAsset(name, "null"), "")) && !Parses(MakeAnswer("v1.12.3", MakeAsset(name, "\"sha256:12\""), "")) &&
          !Parses(MakeAnswer("v1.12.3", MakeAsset(name, "\"sha256:" + std::string(64, 'x') + "\""), "")), "or without its hash");
    Check(!Parses("") && !Parses("<html>") && !Parses(R"({"message":"API rate limit exceeded"})"), "and what isn't a release");
    bool ok = true;
    for (size_t size = 0; size < answer.find(Hash) + Hash.size(); size++)
        ok &= !Parses(answer.substr(0, size));
    Check(ok, "and one that is cut off");
}

static void TestVersions()
{
    Check(Release_IsNewer("0.10.0", "0.9.1") && Release_IsNewer("1.0.0", "0.99.99") && Release_IsNewer("0.9.10", "0.9.9"), "versions are compared as numbers");
    Check(!Release_IsNewer("0.9.1", "0.9.1") && !Release_IsNewer("0.9.1", "0.10.0") && !Release_IsNewer("1.2.3", "2.0.0"), "the same one isn't newer, and an older one neither");
    Check(!Release_IsNewer("", "0.9.1") && !Release_IsNewer("9.9", "0.9.1") && !Release_IsNewer("9.9.9 ", "0.9.1"), "and what isn't a version neither");
    Check(!Release_IsNewer("2.-1.0", "1.0.0") && !Release_IsNewer("2.4294967296.0", "1.0.0"), "negative and overflowing version numbers are refused");
}

static bool Reads(const std::string& zip)
{
    std::vector<ZipFile> files;
    return Zip_Read(zip, &files);
}

static void TestZip()
{
    const std::string packed("\xCB\xC8\x04\x00", 4); // "hi"
    const std::string zip = MakeZip({ Store("folder/", ""), Store("folder/plain", "text"), { "packed", packed, 2, true }, { "broken", packed, 3, true } });
    std::vector<ZipFile> files;
    std::string data;
    Check(Zip_Read(zip, &files) && files.size() == 4 && files[1].Name == "folder/plain" && files[2].Name == "packed", "it finds the files");
    if (files.size() != 4)
        return;
    Check(Zip_Unpack(files[1], &data) && data == "text", "one that isn't packed");
    Check(Zip_Unpack(files[2], &data) && data == "hi", "one that is");
    Check(!Zip_Unpack(files[3], &data), "one that has another size than it says is refused");

    // in memory of its own, so that a read after the end is found
    bool ok = true;
    for (size_t size = 0; size < zip.size(); size++)
        ok &= !Reads(std::string(zip, 0, size));
    Check(ok, "a zip that is cut off is refused");
    for (size_t bit = 0; bit < zip.size() * 8; bit++)
    {
        std::string broken = zip;
        broken[bit / 8] ^= 1 << (bit % 8);
        if (Zip_Read(broken, &files))
            for (const ZipFile& file : files)
                Zip_Unpack(file, &data);
    }
    Check(!Reads(MakeZip({ { "large", packed, 0x7FFFFFFF, true } })) && !Reads(MakeZip({ { "plain", "text", 9, false } })), "and one that is broken");
}

int main()
{
    TestAnswer();
    TestVersions();
    TestZip();
    return CheckResult();
}
