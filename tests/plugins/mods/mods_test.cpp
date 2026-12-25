// turns mods on and off in a folder on the pc, also when the power goes out or the game starts in between

#include "../../check.h"
#include "../../../plugins/cheats/install.h"
#include "log.h"
#include "sd_card.h"
#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

struct PowerCut {};
static int  g_StepsLeft = -1; // until the power goes out, or -1
static const char* g_FailingMoves; // those with a path that has this in it
static int  g_MovesLeft = -1; // until the game starts, or -1
static bool g_IsRunning, g_HasMovedWhileRunning;

// each change of the sd card is a step
static void Step()
{
    if (g_StepsLeft >= 0 && g_StepsLeft-- == 0)
        throw PowerCut();
}
// the files that the game reads aren't in mods/
static void ChangeFile(const char* path)
{
    if (strstr(path, "/mods/") != nullptr)
        return;
    g_HasMovedWhileRunning |= g_IsRunning;
    g_IsRunning |= g_MovesLeft >= 0 && g_MovesLeft-- == 0;
}
static int TestRename(const char* from, const char* to)
{
    Step();
    // one change, even if none of them is in mods/
    ChangeFile(strstr(from, "/mods/") != nullptr ? to : from);
    return g_FailingMoves != nullptr && (strstr(from, g_FailingMoves) != nullptr || strstr(to, g_FailingMoves) != nullptr) ? -1 : rename(from, to);
}
static int TestRemove(const char* path)
{
    Step();
    ChangeFile(path);
    return remove(path);
}
static int TestRmdir(const char* path)
{
    Step();
    return rmdir(path);
}

// the headers above have to come first, some of them undo these
#define rename TestRename
#define remove TestRemove
#define rmdir TestRmdir
#include "../../../plugins/mods/files.cpp"
#include "../../../plugins/mods/mods.cpp"
#include "../../../src/plugin/log.cpp"
#undef rename
#undef remove
#undef rmdir

static constexpr u64 Id = 0x0400f2c0115b6000;
static const std::string Game = "sdmc:/kaihen/contents/0400f2c0115b6000", State = "sdmc:/kaihen/mods/.state/0400f2c0115b6000";

u64 armGetSystemTick() { return 0; }
u64 armTicksToNs(u64 tick) { return tick; }
Result fsInitialize() { return 0; }
void fsExit() {}
Result fsdevMountSdmc() { return 0; }
Result fsdevGetLastResult() { return 0; }
Result fsdevCommitDevice(const char*) { Step(); return 0; }
Result fsdevUnmountAll() { return 0; }

using Files = std::map<std::string, std::string>; // what is in them

// as seen from the game's folder
static const std::string CodeFolder = "../../exefs_patches/", NroFolder = "../../nro_patches/", Ours = "nx2-imgui 0400f2c0115b6000 ";

static void Write(const std::string& path, const std::string& text)
{
    for (size_t slash = path.find('/'); slash != std::string::npos; slash = path.find('/', slash + 1))
        mkdir(path.substr(0, slash).c_str(), 0700);
    FILE* f = fopen(path.c_str(), "wb");
    fwrite(text.data(), 1, text.size(), f);
    fclose(f);
}

static void Write(const Files& files)
{
    for (const auto& [path, text] : files)
        Write(Game + "/" + path, text);
}

// without what the plugin itself adds
static Files List(const std::string& path = "")
{
    Files files;
    if (path.empty())
    {
        files = List(CodeFolder);
        files.merge(List(NroFolder));
    }
    std::vector<Entry> entries;
    ReadFolder(Game + "/" + path, &entries);
    for (const Entry& entry : entries)
    {
        const std::string child = path + entry.Name;
        if (entry.IsFolder)
            files.merge(List(child + "/"));
        else if (path != "mods/" && entry.Name != "on.flag" && entry.Name != "moved.txt")
        {
            char text[256] = {};
            FILE* f = fopen((Game + "/" + child).c_str(), "rb");
            files[child] = std::string(text, fread(text, 1, sizeof(text), f));
            fclose(f);
        }
    }
    return files;
}

static void Clear()
{
    if (system("rm -rf sdmc:/kaihen") != 0)
        exit(1);
}

static GameMods Read()
{
    GameMods game;
    if (!Mods_Read(Id, &game))
        exit(1);
    return game;
}

static const Mod* Find(const GameMods& game, const std::string& name)
{
    for (const Mod& mod : game.Mods)
        if (mod.Name == name)
            return &mod;
    return nullptr;
}

static ModPlan GetPlan(const std::string& name)
{
    const GameMods game = Read();
    const Mod* mod = Find(game, name);
    return mod != nullptr ? Mods_GetPlans(game)[mod - game.Mods.data()] : ModPlan();
}

static ModError GetWorst(const std::vector<ModError>& errors) { return errors.empty() ? ModError_None : *std::max_element(errors.begin(), errors.end()); }

static bool     g_IsDone;
static ModError g_LastError;

// moves what waits, like the thread does
static ModError MoveAll()
{
    GameMods game = Read();
    std::vector<ModError> errors;
    g_IsDone = Mods_Move(game, &errors, [] { return !g_IsRunning; });
    return g_LastError = GetWorst(errors);
}

static ModError Change(const std::function<void(GameMods&)>& change)
{
    GameMods game = Read();
    const GameMods before = game;
    change(game);
    std::vector<ModError> errors;
    Mods_Save(before, game, &errors);
    return GetWorst(errors) != ModError_None ? GetWorst(errors) : MoveAll();
}

static ModError Set(const std::string& name, bool wanted)
{
    return Change([&](GameMods& game) { const_cast<Mod*>(Find(game, name))->IsWanted = wanted; });
}

// to the top of the order
static ModError Raise(const std::string& name)
{
    return Change([&](GameMods& game) { std::stable_partition(game.Mods.begin(), game.Mods.end(), [&](const Mod& mod) { return mod.Name == name; }); });
}

static const Files TwoMods = {
    { "mods/A/romfs/data/a.bin", "a" }, { "mods/A/romfs/data/deep/a.bin", "a2" }, { "mods/A/romfs/only_a/x", "x" }, { "mods/A/exefs/subsdk8", "code" }, { "mods/A/readme.txt", "read me" },
    { "mods/B/romfs/data/b.bin", "b" }, { "mods/B/romfs/data/deep/b.bin", "b2" }, { "mods/B/romfs.bin/00", "part" },
};
static const Files AOn = {
    { "romfs/data/a.bin", "a" }, { "romfs/data/deep/a.bin", "a2" }, { "romfs/only_a/x", "x" }, { "exefs/subsdk8", "code" }, { "mods/A/readme.txt", "read me" },
    { "mods/B/romfs/data/b.bin", "b" }, { "mods/B/romfs/data/deep/b.bin", "b2" }, { "mods/B/romfs.bin/00", "part" },
};
static const Files BothOn = {
    { "romfs/data/a.bin", "a" }, { "romfs/data/deep/a.bin", "a2" }, { "romfs/only_a/x", "x" }, { "exefs/subsdk8", "code" }, { "mods/A/readme.txt", "read me" },
    { "romfs/data/b.bin", "b" }, { "romfs/data/deep/b.bin", "b2" }, { "romfs.bin/00", "part" },
};

static void TestSwitching()
{
    Clear();
    std::vector<GameEntry> games;
    Check(Mods_FindGames(&games) && games.empty(), "nothing is found without any mods");
    Write(TwoMods);
    Check(Set("A", true) == ModError_None && List() == AOn, "a mod that is turned on moves into the game's folder");
    Check(Set("B", true) == ModError_None && List() == BothOn, "a second one goes next to it");
    Check(Mods_FindGames(&games) && games.size() == 1 && games[0].Id == Id && games[0].Count == 2 && games[0].OnCount == 2 && !games[0].NeedsMove, "the game is found with both of them");
    Check(Set("B", false) == ModError_None && List() == AOn, "only its own files go back");
    Check(Set("A", false) == ModError_None && List() == TwoMods, "in the end everything is where it was");
    Check(Read().Mods.size() == 2 && !Find(Read(), "A")->IsWanted && !GetPlan("A").NeedsMove(), "and nothing is left to do");
}

using Changes = std::vector<std::function<void()>>;

// after turning them all off
static bool HasAllBack(const Files& start)
{
    bool ok = true;
    for (const Mod& mod : Read().Mods)
        ok &= Set(mod.Name, false) == ModError_None;
    Files left = List();
    for (const auto& [path, text] : start)
        ok &= left[path.starts_with("mods/") ? path : "mods/Other files/" + path] == text;
    return ok && left.size() == start.size();
}

// from each state to the next, with the power going out at each step. then a check after the rest was done
static void CutPower(const char* name, const Files& start, const Changes& changes)
{
    int cuts = 0;
    bool ok = true;
    for (size_t change = 0; change < changes.size(); change++)
    {
        Files before, after;
        for (int step = -1; ; step++)
        {
            Clear();
            Write(start);
            for (size_t i = 0; i < change; i++)
                changes[i]();
            before = List();
            g_StepsLeft = step;
            bool was_cut = false;
            try
            {
                changes[change]();
            }
            catch (PowerCut)
            {
                was_cut = true;
            }
            g_StepsLeft = -1;
            if (step == -1)
            {
                after = List();
                continue;
            }
            if (!was_cut)
                break;
            cuts++;
            // either it was saved in time, or it wasn't
            ok &= MoveAll() == ModError_None && (List() == after || List() == before);
            changes[change]();
            ok &= List() == after;
            // a mod gets all of its files back
            ok &= HasAllBack(start);
        }
    }
    printf("%d power cuts\n", cuts);
    Check(ok && cuts > 20, name);
}

static std::vector<std::string> GetOn()
{
    std::vector<std::string> names;
    for (const Mod& mod : Read().Mods)
        if (mod.IsWanted)
            names.push_back(mod.Name);
    return names;
}

// the same with the game starting before the first file moves, or while any of them does. it's closed later
static void StartGame(const char* name, const Files& start, const Changes& changes)
{
    int starts = 0;
    bool ok = true;
    for (size_t change = 0; change < changes.size(); change++)
    {
        Files after;
        std::vector<std::string> on;
        for (int move = -2; ; move++)
        {
            Clear();
            Write(start);
            for (size_t i = 0; i < change; i++)
                changes[i]();
            g_IsRunning = move == -1;
            g_MovesLeft = std::max(move, -1);
            g_HasMovedWhileRunning = false;
            changes[change]();
            const bool has_started = g_IsRunning, was_stopped = !g_IsDone;
            g_MovesLeft = -1;
            ok &= g_LastError == ModError_None && !g_HasMovedWhileRunning && (has_started || !was_stopped);
            if (move == -2)
            {
                after = List();
                on = GetOn();
                continue;
            }
            if (!has_started)
                break;
            starts++;
            std::vector<GameEntry> games;
            ok &= GetOn() == on && Mods_FindGames(&games) && games.size() == 1 && (games[0].NeedsMove || !was_stopped) && was_stopped == (List() != after);
            g_IsRunning = false;
            ok &= MoveAll() == ModError_None && g_IsDone && List() == after && GetOn() == on && HasAllBack(start);
        }
    }
    printf("%d starts\n", starts);
    Check(ok && starts > 5, name);
}

static const Files Shared = {
    { "mods/A/romfs/data/x", "a" }, { "mods/A/romfs/data/deep/y", "a2" }, { "mods/A/romfs/a", "a3" },
    { "mods/B/romfs/data/X", "b" }, { "mods/B/romfs/data/deep/b", "b2" },
    { "mods/C/romfs/data/deep/y", "c" },
};

static Files Join(Files a, Files b)
{
    a.merge(b);
    return a;
}

// A and B have a patch for the same file. kaihen uses both
static const Files Patched = {
    { "mods/A/romfs/x", "a" }, { "mods/A/exefs/8BEF68ED.ips", "patch a" }, { "mods/A/exefs/subsdk8", "code" },
    { "mods/B/exefs_patches/8BEF68ED.ips", "patch b" }, { "mods/B/exefs_patches/Set/00ff.ips32", "patch b2" }, { "mods/B/exefs_patches/Set/notes.ips", "no patch" },
    { "mods/B/nro_patches/Set/8BEF68ED.ips", "patch b3" }, { "mods/B/nro_patches/Set/deep/00ff.ips", "too deep" },
};
static const Files ACopies = { { CodeFolder + Ours + "A; exefs/8BEF68ED.ips", "patch a" } };
static const Files BCopies = {
    { CodeFolder + Ours + "B; exefs_patches/8BEF68ED.ips", "patch b" }, { CodeFolder + Ours + "B; exefs_patches; Set/00ff.ips32", "patch b2" }, { NroFolder + Ours + "B; nro_patches; Set/8BEF68ED.ips", "patch b3" },
};

static void TestPatches()
{
    Files a_on = Join(Patched, ACopies);
    for (const char* path : { "romfs/x", "exefs/subsdk8" })
    {
        a_on[path] = a_on[std::string("mods/A/") + path];
        a_on.erase(std::string("mods/A/") + path);
    }
    std::vector<GameEntry> games;
    const auto is_settled = [&] { return Mods_FindGames(&games) && games.size() == 1 && games[0].Id == Id && !games[0].NeedsMove; };
    Clear();
    Write(Patched);
    Check(Read().Mods[0].FileCount == 3 && Read().Mods[0].Size == 12 && Read().Mods[1].FileCount == 3 && Read().Mods[1].Size == 23, "patches are among the files of a mod");
    Check(Set("A", true) == ModError_None && List() == a_on && is_settled(), "they are copied to where kaihen reads them");
    Check(Read().Mods[0].FileCount == 3 && Read().Mods[0].Size == 12, "and count once");
    Check(Set("B", true) == ModError_None && List() == Join(a_on, BCopies) && is_settled() && GetPlan("B").LostCount == 0, "each folder with patches gets its own");
    Check(Set("A", false) == ModError_None && Set("B", false) == ModError_None && List() == Patched && is_settled(), "the copies are removed again");
    std::vector<Entry> folders;
    Check(ReadFolder("sdmc:/kaihen/exefs_patches", &folders) && folders.empty() && ReadFolder("sdmc:/kaihen/nro_patches", &folders) && folders.empty(), "and their folders");
    g_FailingMoves = "/exefs_patches/";
    Check(Set("A", true) == ModError_CantMove && List() == Patched && !Find(Read(), "A")->IsWanted, "a mod whose patch can't be copied is turned off");
    g_FailingMoves = nullptr;

    const Files only = { { "mods/A/exefs/8BEF68ED.ips", "patch" }, { "mods/A/exefs/.DS_Store", "" } }, copy = { { CodeFolder + Ours + "A; exefs/8BEF68ED.ips", "patch" } };
    Clear();
    Write(only);
    Check(Set("A", true) == ModError_None && List() == Join(only, copy) && is_settled() && games[0].OnCount == 1, "a mod can have nothing but a patch");
    Write({ { "mods/A/exefs/8BEF68ED.ips", "ptach" } });
    Check(Mods_FindGames(&games) && games[0].NeedsMove && GetPlan("A").NeedsMove(), "a new version of a patch is found, even with the same size");
    Check(MoveAll() == ModError_None && List()[copy.begin()->first] == "ptach" && is_settled(), "and replaces the old one");
    if (system("rm -r sdmc:/kaihen/exefs_patches") != 0)
        exit(1);
    Check(MoveAll() == ModError_None && List()[copy.begin()->first] == "ptach", "a copy that is gone is made again");
    if (rename((Game + "/mods/A").c_str(), (Game + "/mods/A v2").c_str()) != 0)
        exit(1);
    Check(MoveAll() == ModError_None && List()[CodeFolder + Ours + "A v2; exefs/8BEF68ED.ips"] == "ptach" && List().size() == 3 && is_settled(), "a mod can be renamed while it's on");

    const Files others = { { CodeFolder + "someone's/8BEF68ED.ips", "x" }, { CodeFolder + "0400f2c0115b6000 A/8BEF68ED.ips", "x" }, { NroFolder + "nx2-imgui notes/8BEF68ED.ips", "x" } };
    Clear();
    Write(others);
    Check(Mods_FindGames(&games) && games.empty() && Read().Mods.empty(), "patches of others are left alone");
    Write(only);
    Set("A", true);
    if (system(("rm -r " + Game).c_str()) != 0)
        exit(1);
    Check(Mods_FindGames(&games) && games.size() == 1 && games[0].Id == Id && games[0].NeedsMove && games[0].Count == 0, "copies of a deleted mod are found");
    MoveAll();
    // the paths go through it
    mkdir(Game.c_str(), 0700);
    Check(g_LastError == ModError_None && List() == others && Mods_FindGames(&games) && games.empty(), "and removed");

    Clear();
    Write({ { "mods/A/romfs/00ff.ips", "data" }, { "mods/A/exefs/deep/00ff.ips", "ignored" } });
    Check(Set("A", true) == ModError_None && List() == Files{ { "romfs/00ff.ips", "data" }, { "exefs/deep/00ff.ips", "ignored" } } && is_settled(), "files in other folders aren't patches");
    Write({ { "mods/A/romfs/00fe.ips", "data" } });
    Check(Mods_FindGames(&games) && games[0].NeedsMove && GetPlan("A").NeedsMove(), "and move like any other");

    Clear();
    Files many;
    for (int i = 0; i < 64; i++)
        many[CodeFolder + "a/" + std::to_string(10 + i) + ".ips"] = "x";
    Write(many);
    Check(!Mods_HasTooManyPatches(), "kaihen can use 64 patches");
    Write({ { CodeFolder + "b/00.ips", "x" } });
    Check(Mods_HasTooManyPatches(), "but not more");

    Clear();
    Write({ { "exefs/8BEF68ED.ips", "patch" }, { "exefs/subsdk8", "code" } });
    Check(Set("Other files", false) == ModError_None && List() == Files{ { "mods/Other files/exefs/8BEF68ED.ips", "patch" }, { "mods/Other files/exefs/subsdk8", "code" } }, "a patch in the wrong folder gets one too");
    Write({ { "mods/Other files/moved.txt", "exefs/8BEF68ED.ips\n" } });
    Check(Read().Mods[0].FileCount == 2, "it's one file, even if it's still on the list of files in place");
    MoveAll();
    Check(Set("Other files", true) == ModError_None && List()[CodeFolder + Ours + "Other files; exefs/8BEF68ED.ips"] == "patch", "and is used from then on");
}

static void TestInterruptions()
{
    const Files by_hand = { { "romfs/x", "hand" }, { "romfs/deep/y", "hand 2" }, { "mods/A/romfs/x", "a" } };
    const Changes switches = { [] { Set("A", true); }, [] { Set("B", true); }, [] { Set("B", false); }, [] { Set("A", false); } };
    const Changes shared = { [] { Set("B", true); }, [] { Set("A", true); }, [] { Set("C", true); }, [] { Raise("C"); }, [] { Raise("B"); }, [] { Set("B", false); }, [] { Set("B", true); }, [] { Set("C", false); } };
    const Changes with_by_hand = { [] { Set("A", true); Raise("A"); }, [] { Raise("Other files"); }, [] { Raise("A"); }, [] { Set("A", false); } };
    CutPower("after a power cut, the rest is done and no file is lost", TwoMods, switches);
    CutPower("also with patches", Patched, switches);
    StartGame("no patch moves while the game runs either", Patched, switches);
    CutPower("also with mods that have the same files", Shared, shared);
    CutPower("and with files copied by hand", by_hand, with_by_hand);
    StartGame("if the game starts while files move, the others wait until it's closed and nothing is turned off", TwoMods, switches);
    StartGame("also with mods that have the same files", Shared, shared);
    StartGame("and with files copied by hand", by_hand, with_by_hand);
}

// the list is written before the files move, so none of them has moved yet
static void TestCutLists()
{
    const std::string list = "romfs/data/a.bin\nromfs/data/deep/a.bin\nromfs/only_a/x\nexefs/subsdk8\n";
    bool ok = true;
    for (size_t length = 0; length <= list.size(); length++)
        for (const bool goes_on : { true, false })
        {
            Clear();
            Write(TwoMods);
            Write({ { "mods/A/on.flag", "" }, { "mods/A/moved.txt", list.substr(0, length) } });
            if (goes_on)
                ok &= MoveAll() == ModError_None && List() == AOn;
            ok &= Set("A", false) == ModError_None && List() == TwoMods;
        }
    Check(ok, "a list of files that was cut off anywhere is no problem");
}

// what is left when writing to the sd card fails, or the power goes out more than once
static void TestOldLists()
{
    Clear();
    Write({ { "mods/A/romfs/x", "a" }, { "mods/A/moved.txt", "romfs/x\n" }, { "romfs/x", "b" }, { "mods/B/on.flag", "" }, { "mods/B/moved.txt", "romfs/x\n" }, { "mods/order.txt", "A\nB\n" } });
    Check(MoveAll() == ModError_None && List() == Files{ { "mods/A/romfs/x", "a" }, { "romfs/x", "b" } } && Find(Read(), "A")->Placed.empty(), "a file that two mods have on their list stays with the one that is there");

    Clear();
    Write({ { "romfs/x", "hand" }, { "mods/A/romfs/x", "a" }, { "mods/order.txt", "Other files\nA\n" } });
    MakeFolder(Game + "/mods/Other files");
    Check(Read().Mods.size() == 2 && Read().Mods[0].Name == "Other files" && Read().Mods[0].IsByHand, "an empty folder for the other files is used again");

    bool ok = true;
    for (int step = 0; step < 10; step++)
    {
        Clear();
        Write({ { "mods/order.txt.tmp", "A\n" } });
        g_StepsLeft = step;
        try
        {
            WriteLines(Game + "/mods/order.txt", { "B" });
        }
        catch (PowerCut)
        {
        }
        g_StepsLeft = -1;
        std::vector<std::string> lines;
        ok &= ReadLines(Game + "/mods/order.txt", &lines) && (lines == std::vector<std::string>{ "A" } || lines == std::vector<std::string>{ "B" });
    }
    Check(ok, "a list survives a power cut after a power cut");
}

static void TestOrder()
{
    Clear();
    Write(Shared);
    Write({ { "mods/A/romfs/.DS_Store", "a" }, { "mods/C/romfs/.DS_Store", "c" }, { "mods/D/D/romfs/d", "d" } });
    Set("B", true);
    Files files = List();
    Check(files["romfs/data/X"] == "b" && files["romfs/data/deep/b"] == "b2", "the first one gets all of its files");
    Check(Set("A", true) == ModError_None && !List().contains("romfs/data/X") && List()["romfs/data/x"] == "a", "one that is higher in the list takes its place, whatever the case of the letters");
    ModPlan plan = GetPlan("B");
    Check(plan.LostCount == 1 && plan.Winner == 0 && !plan.NeedsMove() && List()["romfs/data/deep/b"] == "b2", "the other files of the lower one stay on");
    Check(Set("C", true) == ModError_None && GetPlan("C").LostCount == 1 && Find(Read(), "C")->Placed.empty(), "a mod can lose all of its files");
    Check(Raise("C") == ModError_None && List()["romfs/data/deep/y"] == "c" && List()["mods/A/romfs/data/deep/y"] == "a2", "until it's moved up");
    Raise("B");
    plan = GetPlan("A");
    Check(plan.LostCount == 2 && plan.Winner == -1 && List()["romfs/a"] == "a3", "more than one mod can win");
    Check(Read().Mods[0].Name == "B" && Read().Mods[1].Name == "C" && Read().Mods[2].Name == "A", "the order is kept");
    Write({ { "mods/1/romfs/a", "1" }, { "romfs/hand", "hand" } });
    const std::vector<Mod> mods = Read().Mods;
    Check(mods.back().Name == "1", "a new mod is the last one");
    Check(mods.size() == 6 && mods[4].IsByHand, "files copied by hand come before it, but after the others");
    remove((Game + "/romfs/hand").c_str());
    Write({ { "mods/B/romfs/a", "b3" } });
    MoveAll();
    Set("1", true);
    Check(GetPlan("1").LostCount == 1 && GetPlan("1").Winner == 0, "if several mods have the same file, it's the first one's");
    Set("1", false);
    remove((Game + "/romfs/a").c_str());
    MoveAll();
    for (const char* name : { "A", "B", "C" })
        Set(name, false);
    files = List();
    bool ok = std::none_of(files.begin(), files.end(), [](const auto& file) { return file.first.starts_with("romfs/") && !file.first.ends_with(".DS_Store"); });
    for (const auto& [path, text] : Shared)
        ok &= files[path] == text;
    Check(ok, "turned off, each has its own files again");
    Check(Find(Read(), "D")->Files.empty(), "a mod in one folder too many has no files");
}

static void TestSets()
{
    Clear();
    Write(TwoMods);
    Set("A", true);
    Change([](GameMods& game) { game.Sets = { { "Set 1", { "A" } }, { "Both", { "A", "B" } } }; game.AllOff = { "A" }; });
    GameMods game = Read();
    Check(game.Sets.size() == 2 && game.Sets[0] == ModSet{ "Both", { "A", "B" } } && game.AllOff == std::vector<std::string>{ "A" }, "sets are kept");
    rename((Game + "/mods/Both.set").c_str(), (Game + "/mods/Both.set.tmp").c_str());
    Check(Read().Sets == game.Sets, "also if writing one was cut off at the end");
    Change([](GameMods& game) { game.Sets.erase(game.Sets.begin()); game.AllOff.clear(); });
    Check(Read().Sets.size() == 1 && Read().Sets[0].Name == "Set 1" && Read().AllOff.empty(), "and can be removed");
    Check(Read().Mods.size() == 2, "none of it looks like a mod");
}

static void TestDetails()
{
    Clear();
    Write({ { "mods/A/romfs/x", "12345" }, { "mods/A/romfs/y", "123" }, { "mods/A/mod.ini", "name=Other\r\nversion = 1.2\r\nauthor=Someone\r\nsummary=Does a=b things\r\n" }, { "mods/B/romfs/x", "1" }, { "romfs/hand", "1234567" } });
    ModDetails details;
    Check(Mods_ReadDetails(Id, *Find(Read(), "A"), &details) && Find(Read(), "A")->Size == 8 && details.Version == "1.2" && details.Author == "Someone" && details.Description == "Does a=b things", "a mod can say what it is");
    Write({ { "mods/B/mod.ini", "\xEF\xBB\xBFsummary=One\\nTwo\\n\r\nauthor=B\r\n" } });
    Check(Mods_ReadDetails(Id, *Find(Read(), "B"), &details) && details.Description == "One\nTwo" && details.Author == "B", "with several lines, and written by any editor");
    Set("B", true);
    Set("A", true);
    Raise("B");
    Check(Find(Read(), "A")->Size == 8, "its size is the same while some of it is on");
    Check(Mods_ReadDetails(Id, *Find(Read(), "Other files"), &details) && Find(Read(), "Other files")->Size == 7 && details.Version.empty(), "one without a folder has a size too");
}

static void TestCopiedFolder()
{
    Clear();
    Write({ { "mods/A/romfs/x", "x" }, { "mods/A/romfs/deep/y", "y" } });
    Set("A", true);
    if (system(("cp -r '" + Game + "/mods/A' '" + Game + "/mods/A - Copy'").c_str()) != 0)
        exit(1);
    Check(MoveAll() == ModError_Incomplete && List()["romfs/x"] == "x" && List()["romfs/deep/y"] == "y", "a copy of the folder of a mod that is on doesn't take its files, and says that it has none");
    Check(Set("A", false) == ModError_None && List()["mods/A/romfs/x"] == "x" && List()["mods/A/romfs/deep/y"] == "y", "the mod gets them back");
}

static void TestLongNames()
{
    for (const size_t length : { 60, 110, 200 })
    {
        Clear();
        // characters of three bytes
        std::string name;
        while (name.size() + 3 <= length)
            name += "\u3042";
        const std::string id(40, 'A');
        for (const char* mod : { "1", "2" })
            Write({ { "mods/" + name + mod + "/exefs_patches/" + name + "/" + id + ".ips", mod } });
        bool ok = Set(name + "1", true) == ModError_None && Set(name + "2", true) == ModError_None;
        int count = 0;
        for (const Mod& mod : Read().Mods)
            for (const Patch& patch : mod.Patches)
                count += patch.IsSame && patch.Target.size() <= strlen("sdmc:") + 256 && patch.Target.ends_with("/" + id + ".ips");
        ok &= count == 2 && Set(name + "1", false) == ModError_None && Set(name + "2", false) == ModError_None && !Read().Mods[0].Patches[0].IsThere;
        Check(ok, "patches with long names stay short enough for kaihen");
    }
}

static void TestImages()
{
    Clear();
    Write({ { "mods/Full/romfs.bin", "all" }, { "mods/Full/romfs.replace", "" }, { "mods/Small/romfs.bin", "some" } });
    Set("Full", true);
    Check(List().contains("romfs.replace"), "a mod can replace all of the game's files");
    Set("Small", true);
    Raise("Small");
    Check(List()["romfs.bin"] == "some" && !List().contains("romfs.replace"), "but not with the files of another mod");
    Raise("Full");
    Check(List()["romfs.bin"] == "all" && List().contains("romfs.replace"), "and again once its own are used");
}

static void TestOthers()
{
    Clear();
    std::string helper(0x100, 0);
    helper.replace(0, 4, "NSO0").replace(0x40, 16, "nx2-imgui-cheats");
    Write({ { "romfs/hand/x", "hand" }, { "exefs/subsdk9", helper } });
    std::vector<GameEntry> games;
    Check(Mods_FindGames(&games) && games.size() == 1 && games[0].HasByHand, "a game with only files copied by hand is found");
    Write({ { "mods/A/romfs/hand/x", "a" }, { "mods/B/exefs/subsdk9", "b" }, { "mods/K/romfs/k", "ours" }, { "romfs/hand/y", "hand too" }, { "romfs/k", "kaimods" } });
    Write(State + "/some-mod.on", "kaihen/contents/0400f2c0115b6000/romfs/k\t7\t0\n");
    Check(Find(Read(), "Other files")->IsByHand && Find(Read(), "Other files")->Files.size() == 2, "files copied by hand are one mod, without those of kaimods and the cheat plugin");
    Check(GetPlan("B").BlockedBy == Blocker_Cheats && GetPlan("K").BlockedBy == Blocker_KaiMods, "a mod can't replace those two");
    Check(Set("K", true) == ModError_None && Set("B", true) == ModError_None && List()["romfs/k"] == "kaimods" && List()["exefs/subsdk9"] == helper, "even if it's on");
    Check(Set("A", true) == ModError_None && List()["romfs/hand/x"] == "hand", "a new mod doesn't replace the ones copied by hand at first");
    Check(Raise("A") == ModError_None && List()["romfs/hand/x"] == "a" && List()["romfs/hand/y"] == "hand too" && List()["mods/Other files/romfs/hand/x"] == "hand", "but it can replace the ones copied by hand, then they get a folder");
    Set("A", false);
    Check(List()["romfs/hand/x"] == "hand", "and come back later");
    Check(Set("Other files", false) == ModError_None, "they can be turned off");
    Files files = List();
    Check(files["mods/Other files/romfs/hand/x"] == "hand" && files["romfs/k"] == "kaimods" && files["exefs/subsdk9"] == helper && !files.contains("romfs/hand/x"), "and the others stay");
    Set("A", true);
    Write({ { "romfs/new", "new" } });
    Check(Find(Read(), "Other files 2") != nullptr, "more files copied by hand get another name");

    // kaimods has set ours aside and put its own there
    Write(Game + "/romfs/hand/x", "kaimods");
    Write(State + "/another.on", "kaihen/contents/0400f2c0115b6000/romfs/hand/x\t7\t1\n");
    Set("A", false);
    Check(List()["romfs/hand/x"] == "kaimods" && GetPlan("A").BlockedBy == Blocker_KaiMods, "a file that kaimods replaced isn't moved away");
    remove((State + "/another.on").c_str());
    Write(Game + "/romfs/hand/x", "a");
    Check(MoveAll() == ModError_None && List()["mods/A/romfs/hand/x"] == "a", "it is once kaimods put it back");
    Set("A", true);
    remove((Game + "/romfs/hand/x").c_str());
    Check(Set("A", false) == ModError_Incomplete, "it says if a file is gone");
}

static void TestKaiMods()
{
    Clear();
    const std::string path = "kaihen/contents/0400f2c0115b6000/romfs/";
    Write({ { "romfs/on", "kaimods" } });
    Write(State + "/some-mod.on", path + "on\t7\t0\n");
    std::vector<GameEntry> games;
    Check(Mods_FindGames(&games) && games.empty(), "a game with only mods of kaimods isn't listed");
    Write({ { "romfs/hand", "hand" } });
    Check(Mods_FindGames(&games) && games.size() == 1 && games[0].HasByHand, "with other files next to them it is");
    remove((Game + "/romfs/hand").c_str());

    // the power went out while it turned one on. it had set aside a file, and copied two
    Write({ { "romfs/replaced", "kaimods" }, { "romfs/new", "kaim" }, { "mods/A/romfs/new", "a" } });
    Write(State + "/another.journal", "B\t" + path + "replaced\nC\t" + path + "replaced\nC\t" + path + "new\n");
    Check(Read().Mods.size() == 1 && GetPlan("A").BlockedBy == Blocker_KaiMods, "what kaimods didn't finish is its own too");
    Check(Set("A", true) == ModError_None && List()["romfs/new"] == "kaim", "and isn't replaced");
}

static void TestUnreadable()
{
    Clear();
    Write(TwoMods);
    Set("A", true);
    const std::string bad = "sdmc:/kaihen/contents/0100000000010000";
    if (mkdir(bad.c_str(), 0700) != 0 || symlink("mods", (bad + "/mods").c_str()) != 0) // it leads to itself
        exit(1);
    std::vector<GameEntry> games;
    Check(Mods_FindGames(&games) && games.size() == 2, "a game that can't be read is still found");
    std::sort(games.begin(), games.end(), [](const GameEntry& a, const GameEntry& b) { return a.Id < b.Id; });
    Check(games.size() == 2 && !games[0].CanRead && games[0].NeedsMove && games[1].CanRead && !games[1].NeedsMove && games[1].OnCount == 1, "and so are the others");
}

static void TestCheats()
{
    Clear();
    Write({ { "exefs/subsdk7", "hand" } });
    std::string data(0x200, 0);
    data.replace(0, 4, "NSO0").replace(0x40, 16, "nx2-imgui-cheats");
    const HelperFile helper = { data.data(), data.size(), "1.2" };
    Check(Install_Add(Id, helper) && Read().Mods.size() == 2 && Find(Read(), "Cheat Helper")->IsWanted && !GetPlan("Cheat Helper").NeedsMove() && Read().Cheats.empty(), "the helper of the cheat plugin is a mod that is on");
    ModDetails details;
    Check(Mods_ReadDetails(Id, *Find(Read(), "Cheat Helper"), &details) && details.Version == "1.2" && Find(Read(), "Cheat Helper")->Size == data.size() && !details.Description.empty(), "it has details");
    Check(Set("Cheat Helper", false) == ModError_None && Install_GetState(Id, helper) == Install_Off && !List().contains("exefs/subsdk8"), "it can be turned off");
    Check(Set("Cheat Helper", true) == ModError_None && Install_GetState(Id, helper) == Install_Added, "and on");
    Set("Cheat Helper", false);
    Check(Install_Add(Id, helper) && Install_GetState(Id, helper) == Install_Added && Find(Read(), "Cheat Helper")->Own.empty() && !GetPlan("Cheat Helper").NeedsMove(), "the cheat plugin can add it again");
    // 0.6.0 and older called it that
    Write({ { "mods/order.txt", "Cheat helper\nOther files\n" } });
    Check(Read().Mods[0].Name == "Cheat Helper", "it keeps its place in the list");
    Set("Cheat Helper", false);
    Check(Install_RemoveAll(helper) == 1 && Find(Read(), "Cheat Helper") == nullptr && List() == Files{ { "exefs/subsdk7", "hand" } }, "and remove it while it's off");
}

static void TestChanges()
{
    Clear();
    Write({ { "mods/A/romfs/x", "old" }, { "mods/A/romfs/y", "y" } });
    Set("A", true);
    Write({ { "mods/A/romfs/x", "new" }, { "mods/A/romfs/z", "z" } });
    Check(MoveAll() == ModError_None && List() == Files{ { "romfs/x", "new" }, { "romfs/y", "y" }, { "romfs/z", "z" } }, "a new version replaces the old one");
    Write({ { "mods/A/romfs/x", "newer" } });
    Check(Set("A", false) == ModError_None && List() == Files{ { "mods/A/romfs/x", "newer" }, { "mods/A/romfs/y", "y" }, { "mods/A/romfs/z", "z" } }, "also when it's turned off");
    g_FailingMoves = "";
    const Files before = List();
    Check(Set("A", true) == ModError_CantMove && List() == before, "nothing changes if its files can't be moved");
    g_FailingMoves = nullptr;
    Check(!Find(Read(), "A")->IsWanted && Find(Read(), "A")->Placed.empty(), "and it's off");
    Write({ { "romfs", "a file" } });
    Check(Set("A", true) != ModError_None && List()["mods/A/romfs/y"] == "y" && List()["romfs"] == "a file", "a file where a folder should be is no problem either");

    Clear();
    Write({ { "mods/A/romfs/x", "a" }, { "mods/A/romfs/y/y", "a" }, { "mods/B/romfs/x", "b" }, { "romfs/y", "not a folder" } });
    Set("B", true);
    Check(Set("A", true) == ModError_CantMove && List()["romfs/x"] == "b" && List()["mods/A/romfs/x"] == "a" && !Find(Read(), "A")->IsWanted, "a mod that can't be turned on gives the files back to the others");
    const Files after = List();
    bool ok = true;
    for (int move = 0; move < 4; move++)
    {
        g_MovesLeft = move;
        Set("A", true);
        ok &= g_IsRunning && !g_HasMovedWhileRunning;
        g_IsRunning = false;
        MoveAll();
        ok &= List() == after && GetOn() == std::vector<std::string>{ "Other files", "B" };
    }
    g_MovesLeft = -1;
    Check(ok, "also if the game starts in between");
}

int main()
{
    Log_SetName("test");
    char folder[] = "/tmp/mods_test.XXXXXX";
    if (mkdtemp(folder) == nullptr || chdir(folder) != 0 || mkdir("sdmc:", 0700) != 0)
        return 1;
    TestSwitching();
    TestPatches();
    TestInterruptions();
    TestCutLists();
    TestOldLists();
    TestOrder();
    TestSets();
    TestDetails();
    TestOthers();
    TestCopiedFolder();
    TestLongNames();
    TestImages();
    TestKaiMods();
    TestUnreadable();
    TestCheats();
    TestChanges();
    if (chdir("/") != 0 || system((std::string("rm -r ") + folder).c_str()) != 0)
        return 1;
    return CheckResult();
}
