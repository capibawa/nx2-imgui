#include "patches.h"
#include "main_module.h"
#include "nx2-imgui/overlay.h"
#include "settings.h"
#include <algorithm>
#include <errno.h>
#include <stdio.h>

static constexpr size_t MaxFileSize = 0x10000;

struct Change
{
    FrameRate Rate;
    u32       Offset; // from the start of the game's code
    u32       Own, Wanted;
};

static std::vector<Change> g_Changes;
static std::string         g_FileName, g_Path, g_Error; // that isn't in the log yet
static const char*         g_Failure = "";
static u64                 g_Start, g_Size; // of the game's code and data
static PatchState          g_State;
static bool                g_HasLooked, g_IsChecked, g_IsBlocked;
static FrameRate           g_Applied;

void Patches_Reset()
{
    g_Changes.clear();
    g_FileName.clear();
    g_Path.clear();
    g_Error.clear();
    g_Failure = "";
    g_Start = g_Size = 0;
    g_State = PatchState_Unknown;
    g_HasLooked = g_IsChecked = g_IsBlocked = false;
    g_Applied = FrameRate_Own;
}

void Patches_FindGame(Game& game)
{
    if (g_HasLooked)
        return;
    g_HasLooked = true;
    const MainModule main = FindMainModule(game);
    if (main.Id.empty())
    {
        g_State = PatchState_None;
        return;
    }
    g_Start = main.Start;
    g_Size = main.End - g_Start;
    g_FileName = main.Id + ".txt";
    g_Path = "sdmc:/config/nx2-imgui-game-tuner/patches/" + g_FileName;
}

// with all its digits, or it would take a file that was cut off
static bool ParseCode(std::string_view text, u32* out) { return text.size() == 8 && Config::ParseWhole(text, out, 16); }

// like [120], and then 1a2b3c = 7100111f 7100211f. returns the first line that is wrong, or an empty one
static std::string_view Parse(const char* text)
{
    u32 rate = FrameRate_Own;
    return Config::Read(text, [&](std::string_view name, std::string_view value)
    {
        if (name.empty() || name[0] == '#')
            return true;
        if (name[0] == '[')
        {
            rate = FrameRate_30;
            while (rate <= FrameRate_120 && name != "[" + std::string(FrameRateValues[rate]) + "]")
                rate++;
            return rate <= FrameRate_120;
        }
        value = Config::Trim(value);
        const size_t space = std::min(value.find(' '), value.size());
        Change change = { (FrameRate)rate, 0, 0, 0 };
        if (rate == FrameRate_Own || rate > FrameRate_120 || !Config::ParseWhole(name, &change.Offset, 16) || change.Offset % 4 != 0 || change.Offset >= g_Size ||
            !ParseCode(value.substr(0, space), &change.Own) || !ParseCode(Config::Trim(value.substr(space)), &change.Wanted))
            return false;
        // the game only has one own value there
        for (const Change& other : g_Changes)
            if (other.Offset == change.Offset && (other.Rate == change.Rate || other.Own != change.Own))
                return false;
        g_Changes.push_back(change);
        return true;
    });
}

static void Fail(const char* failure, std::string_view detail = "")
{
    g_Failure = failure;
    g_Error = "can't use " + g_Path + ": " + failure + std::string(detail);
    g_Changes.clear();
    g_State = PatchState_Failed;
}

static void Load()
{
    FILE* f = fopen(g_Path.c_str(), "rb");
    if (f == nullptr)
    {
        if (errno != ENOENT)
            return Fail("it can't be read");
        g_State = PatchState_None;
        return;
    }
    std::string text(MaxFileSize, 0);
    text.resize(fread(text.data(), 1, text.size(), f));
    const bool ok = !ferror(f) && fgetc(f) == EOF;
    fclose(f);
    if (!ok)
        return Fail("it can't be read", ", or is too large");
    if (text.find('\0') != text.npos)
        return Fail("it has a mistake", ", there's a zero byte in it");
    if (const std::string_view wrong = Parse(text.c_str()); !wrong.empty())
        return Fail("it has a mistake", ", invalid line: " + std::string(wrong));
    if (g_Changes.empty())
        return Fail("it has a mistake", ", there are no changes in it");
    g_State = PatchState_Ready;
    Overlay_Log("found %s", g_Path.c_str());
}

void Patches_UseSdCard()
{
    if (!g_Path.empty() && g_State == PatchState_Unknown && Overlay_OpenSdCard())
        Load();
    if (!g_Error.empty())
        Overlay_Log("%s", g_Error.c_str());
    g_Error.clear();
}

static bool Read(Game& game, const Change& change, u32* out) { return game.Read(g_Start + change.Offset, out, sizeof(*out)); }

static bool HasChange(FrameRate rate, u32 offset)
{
    return std::any_of(g_Changes.begin(), g_Changes.end(), [=](const Change& change) { return change.Rate == rate && change.Offset == offset; });
}

// the plugin may have been restarted, so it can be what any frame rate needs
static bool Fits(const Change& change, u32 value)
{
    return value == change.Own || std::any_of(g_Changes.begin(), g_Changes.end(), [&](const Change& other) { return other.Offset == change.Offset && other.Wanted == value; });
}

static bool Write(Game& game, const Change& change, u32 wanted)
{
    u32 value;
    return Read(game, change, &value) && (value == wanted || game.Write(g_Start + change.Offset, &wanted, sizeof(wanted)));
}

// one instruction after the other, while the game runs. so they are made from top to bottom, and taken back from bottom to top
static bool WriteAll(Game& game, FrameRate rate)
{
    for (size_t i = g_Changes.size(); i-- > 0;)
    {
        const Change& change = g_Changes[i];
        if (!HasChange(rate, change.Offset) && !Write(game, change, change.Own))
            return false;
    }
    for (const Change& change : g_Changes)
        if (change.Rate == rate && !Write(game, change, change.Wanted))
            return false;
    return true;
}

static bool Apply(Game& game, FrameRate rate)
{
    if (g_State != PatchState_Ready || (g_IsChecked && rate == g_Applied))
        return true;
    for (size_t i = 0; !g_IsChecked && i < g_Changes.size(); i++)
    {
        const Change& change = g_Changes[i];
        u32 value;
        if (!Read(game, change, &value))
            return false;
        if (!Fits(change, value))
        {
            char text[64];
            snprintf(text, sizeof(text), ", %x has %08x", change.Offset, value);
            Fail("the game's code is different", text);
            return true;
        }
    }
    // if only a part of it works, no frame rate counts as applied
    g_IsChecked = WriteAll(game, rate);
    g_Applied = rate;
    return g_IsChecked;
}

bool Patches_Apply(Game& game, FrameRate rate)
{
    const bool ok = Apply(game, rate);
    if (!ok && !g_IsBlocked)
        g_Error = "can't change the game's code yet, trying again";
    g_IsBlocked = !ok;
    return ok;
}

const std::string& Patches_GetFileName() { return g_FileName; }
const char* Patches_GetFailure() { return g_Failure; }

PatchState Patches_GetState() { return g_IsBlocked ? PatchState_Blocked : g_State; }

bool Patches_HasRate(FrameRate rate)
{
    return std::any_of(g_Changes.begin(), g_Changes.end(), [=](const Change& change) { return change.Rate == rate; });
}
