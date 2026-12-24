// reads the names of games from a fake console

#include "../check.h"
#include "../../examples/overlay/mods/inflate.h"
#include "../../examples/overlay/mods/names.h"
#include <map>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <utility>

// 32 languages by zlib: "Example Game", "Beispiel", "Exemple", all from "Someone", and 29 empty ones
static const u8 Packed[] = {
    237, 212, 193, 13, 128, 32, 20, 68, 65, 75, 177, 22, 19, 98, 1, 86, 192, 225, 31, 72, 64, 72, 188, 80, 190, 177,
    7, 111, 204, 180, 176, 47, 155, 102, 110, 163, 198, 126, 230, 22, 27, 203, 185, 122, 139, 126, 175, 59, 253, 17, 229, 25,
    37, 170, 18, 244, 191, 162, 52, 227, 251, 127, 33, 232, 31, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 248, 201, 11,
};

static std::map<std::pair<u64, u8>, NacpStruct> g_Games;
static int    g_Reads, g_Sessions, g_Logs;
static Result g_NsResult;

Result nsInitialize() { g_Sessions += g_NsResult == 0; return g_NsResult; }
void nsExit() { g_Sessions--; }
void Overlay_Log(const char*, ...) { g_Logs++; }
Result nsGetApplicationControlData2(NsApplicationControlSource, u64 id, NsApplicationControlData* out, size_t size, u8, u8 index, u64* actual_size, u32*)
{
    g_Reads++;
    const auto game = g_Games.find({ id, index });
    if (game == g_Games.end() || size < sizeof(*out))
        return 0x1234;
    out->nacp = game->second;
    *actual_size = sizeof(*out);
    return 0;
}
Result nacpGetLanguageEntry(NacpStruct* nacp, NacpLanguageEntry** entry)
{
    *entry = nacp->lang_data.lang[1].name[0] != 0 ? &nacp->lang_data.lang[1] : nullptr; // the console is german
    return 0;
}

static void AddGame(u64 id, u8 index, const char* name)
{
    NacpStruct& nacp = g_Games[{ id, index }] = {};
    strcpy(nacp.lang_data.lang[1].name, name);
}

static void AddPackedGame(u64 id, u16 size)
{
    NacpStruct& nacp = g_Games[{ id, 0 }] = {};
    nacp.titles_data_format = 1;
    nacp.lang_data.compressed_data.buffer_size = size;
    memcpy(nacp.lang_data.compressed_data.buffer, Packed, sizeof(Packed));
}

int main()
{
    AddGame(0x0100000000010000, 0, "Switch game");
    Check(GetGameName(0x0100000000010000) == "Switch game" && g_Logs == 0, "a name");
    g_Reads = 0;
    Check(GetGameName(0x0100000000010000) == "Switch game" && g_Reads == 0, "asks only once");

    AddPackedGame(0x0400000000020000, sizeof(Packed));
    Check(GetGameName(0x0400000000020000) == "Beispiel", "a compressed name");

    AddGame(0x0100000000030000, 0, "Plain");
    AddGame(0x0100000000030000, 1, "Plain - Switch 2 Edition");
    Check(GetGameName(0x0400000000030000) == "Plain - Switch 2 Edition", "a switch 2 edition");
    Check(GetGameName(0x0100000000030000) == "Plain", "the game it belongs to");

    g_Logs = 0;
    Check(GetGameName(0x0100000000abc000) == "0100000000abc000" && g_Logs > 0, "a game that isn't there");
    AddPackedGame(0x0100000000040000, 40);
    Check(GetGameName(0x0100000000040000) == "0100000000040000", "a cut-off name");
    AddPackedGame(0x0100000000050000, 0xFFFF);
    Check(GetGameName(0x0100000000050000) == "0100000000050000", "a size that can't be right");
    g_NsResult = 1;
    Check(GetGameName(0x0100000000060000) == "0100000000060000", "no service");
    g_NsResult = 0;
    AddGame(0x0100000000060000, 0, "Later");
    Check(GetGameName(0x0100000000060000) == "Later", "it's tried again");
    Check(g_Sessions == 0, "closes the service");

    // stored and fixed blocks, and every way to break the data must end without a crash
    u8 out[32 * sizeof(NacpLanguageEntry)];
    const u8 stored[] = { 1, 2, 0, 0xFD, 0xFF, 'h', 'i' }, fixed[] = { 0xCB, 0xC8, 0x04, 0x00 };
    Check(Inflate(stored, sizeof(stored), out, sizeof(out)) == 2 && memcmp(out, "hi", 2) == 0, "stored");
    Check(Inflate(fixed, sizeof(fixed), out, sizeof(out)) == 2 && memcmp(out, "hi", 2) == 0, "fixed codes");
    Check(Inflate(Packed, sizeof(Packed), out, sizeof(out)) == sizeof(out) && Inflate(Packed, sizeof(Packed), out, sizeof(out) - 1) == 0, "too small");
    bool stays_inside = true;
    for (size_t bit = 0; bit < sizeof(Packed) * 8; bit++)
    {
        u8 broken[sizeof(Packed)];
        memcpy(broken, Packed, sizeof(Packed));
        broken[bit / 8] ^= 1 << (bit % 8);
        stays_inside &= Inflate(broken, sizeof(broken), out, sizeof(out)) <= sizeof(out);
    }
    Check(stays_inside, "broken data");
    return CheckResult();
}
