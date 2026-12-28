#include "manager.h"
#include "clock.h"
#include "link.h"
#include "log.h"
#include "names.h"
#include <algorithm>
#include <kaihen.h>
#include <utility>

static constexpr u64    OpenPollMs = 50, ClosedPollMs = 500;
static constexpr u64    AskMs = 100;           // how often to ask what runs while files move
static constexpr int    AskTries = 10;
static constexpr s64    AskAgainNs = 10000000;
static constexpr u64    ClosedMs = 1000;       // without a call, the menu was closed
static constexpr int    Priority = 0x2C;       // the same as the menu
static constexpr size_t StackSize = 0x20000;   // it goes into folders in folders
static constexpr Result NoProcess = MAKERESULT(15, 1);

enum ChangeType
{
    Change_Wanted,     // Name, IsWanted
    Change_Order,      // Names
    Change_AllOff,
    Change_TurnBackOn,
    Change_AddSet,     // Name, Names
    Change_UseSet,     // Names
    Change_RemoveSet,  // Name
};

struct Change
{
    ChangeType               Type;
    std::string              Name;
    std::vector<std::string> Names;
    bool                     IsWanted;
    u64                      Id;
};

struct Failure
{
    u64         Id;
    std::string Name;
    ModError    Error;
    bool        WasShown;
};

static Thread g_Thread;
static Mutex  g_Lock;
// these need the lock
static Manager             g_Manager;
static std::vector<Change> g_Changes;
static u64                 g_CalledAt;
static bool                g_WasOpened, g_NeedsRead;
static std::optional<u64>  g_Next; // what is shown once it was read
static u64                 g_NextAt, g_DetailsAt;

// only for the thread
static std::vector<u64>     g_Waiting; // games with files to move
static std::vector<Failure> g_ModErrors;

static u64 GetNextShown() { return g_Next.value_or(g_Manager.Shown); }

static Result AskForGame(u64* pid, u64* program_id)
{
    Result rc = pmdmntInitialize();
    if (R_FAILED(rc))
        return rc;
    rc = pmdmntGetApplicationProcessId(pid);
    if (R_SUCCEEDED(rc))
        rc = pmdmntGetProgramId(program_id, *pid);
    pmdmntExit();
    return rc;
}

static u64 FindRunningGame(u64* out_pid = nullptr)
{
    static Result last_error;
    u64 pid = 0, program_id = 0;
    Result rc = AskForGame(&pid, &program_id);
    // it can fail for a moment, kaihen and other plugins ask the same service
    for (int i = 0; i < AskTries && R_FAILED(rc) && rc != NoProcess; i++)
    {
        svcSleepThread(AskAgainNs);
        rc = AskForGame(&pid, &program_id);
    }
    if (out_pid != nullptr)
        *out_pid = pid;
    if (R_SUCCEEDED(rc) || rc == NoProcess)
    {
        last_error = 0;
        return R_SUCCEEDED(rc) ? ModsGetId(program_id) : 0;
    }
    if (rc != last_error)
        Overlay_Log("can't ask which game runs: 0x%x", rc);
    last_error = rc;
    return UnknownGame;
}

static void ReadLayeredFs(Manager& m)
{
    Service hen;
    if (R_FAILED(Link_OpenHen(&hen)))
        return;
    HenLayeredFsStatus status = {};
    m.IsOff = R_SUCCEEDED(henGetLayeredFsStatus(&hen, &status)) && status.phase >= HenLayeredFsPhase_Failed;
    HenApplicationLaunchStatus launch = {};
    // the route is only set if there was something for romfs. overlay_published counts since the console started
    if (R_SUCCEEDED(henGetApplicationLaunchStatus(&hen, &launch)))
        m.Started = { ModsGetId(launch.program_id), launch.overlay_result, launch.overlay_files, launch.overlay_route != 0 };
    serviceClose(&hen);
}

static std::vector<PatchUse> CheckPatches(const Manager& m, u64 pid)
{
    std::vector<std::vector<std::string>> mods(m.Game.Mods.size());
    bool has_any = false;
    for (size_t i = 0; i < mods.size(); i++)
        for (const Patch& patch : m.Game.Mods[i].Patches)
            // those for nros are only used once the game loads one
            if (patch.IsThere && !patch.Path.starts_with("nro_patches/"))
            {
                mods[i].push_back(patch.Target);
                has_any = true;
            }
    return has_any && m.Running == m.Shown ? Patches_Check(pid, mods) : std::vector<PatchUse>(mods.size(), PatchUse_None);
}

static std::vector<std::string> GetWanted(const GameMods& game)
{
    std::vector<std::string> names;
    for (const Mod& mod : game.Mods)
        if (mod.IsWanted)
            names.push_back(mod.Name);
    return names;
}

// for the menu and for the sd card, so that both get the same
static void Apply(GameMods& game, const Change& change)
{
    const auto want = [&](const std::vector<std::string>& names)
    {
        for (Mod& mod : game.Mods)
            mod.IsWanted = HasName(names, mod.Name);
    };
    switch (change.Type)
    {
    case Change_Wanted:
        for (Mod& mod : game.Mods)
            if (mod.Name == change.Name)
                mod.IsWanted = change.IsWanted;
        break;
    case Change_Order:
    {
        const auto get_place = [&](const Mod& mod) { return std::find(change.Names.begin(), change.Names.end(), mod.Name); };
        std::stable_sort(game.Mods.begin(), game.Mods.end(), [&](const Mod& a, const Mod& b) { return get_place(a) < get_place(b); });
        break;
    }
    case Change_AllOff:
        game.AllOff = GetWanted(game);
        want({});
        break;
    case Change_TurnBackOn:
        want(game.AllOff);
        game.AllOff.clear(); // even if none of them is there anymore
        break;
    case Change_AddSet:     game.Sets.push_back({ change.Name, change.Names }); break;
    case Change_UseSet:     want(change.Names); break;
    case Change_RemoveSet:  std::erase_if(game.Sets, [&](const ModSet& set) { return IsSameName(set.Name, change.Name); }); break;
    }
    // then there is something else to turn off
    if (std::any_of(game.Mods.begin(), game.Mods.end(), [](const Mod& mod) { return mod.IsWanted; }))
        game.AllOff.clear();
}

static void AddWaiting(u64 id)
{
    if (std::find(g_Waiting.begin(), g_Waiting.end(), id) == g_Waiting.end())
        g_Waiting.push_back(id);
}

static void SetError(u64 id, const std::string& name, ModError error)
{
    std::erase_if(g_ModErrors, [&](const Failure& failure) { return failure.Id == id && failure.Name == name; });
    if (error != ModError_None)
        g_ModErrors.push_back({ id, name, error, false });
}

static void FindWaiting()
{
    std::vector<GameEntry> games;
    if (!Mods_FindGames(&games))
        return;
    g_Waiting.clear();
    for (const GameEntry& game : games)
        if (game.NeedsMove)
            g_Waiting.push_back(game.Id);
}

// all changes of one game
static void Save(u64 id, const std::vector<Change>& changes)
{
    GameMods game;
    if (!Mods_Read(id, &game))
        return;
    // without the lists of files, they can be large and stay the same
    GameMods before = { .Sets = game.Sets, .AllOff = game.AllOff };
    for (const Mod& mod : game.Mods)
        before.Mods.push_back({ .Name = mod.Name, .IsWanted = mod.IsWanted });
    for (const Change& change : changes)
        if (change.Id == id)
            Apply(game, change);
    std::vector<ModError> errors;
    Mods_Save(before, game, &errors);
    // the menu has shown what else failed
    for (size_t i = 0; i < errors.size(); i++)
        SetError(id, game.Mods[i].Name, errors[i]);
    AddWaiting(id);
}

// which mods have files to move. only that is kept, because the plans can be large
static std::vector<bool> FindMoves(const GameMods& game)
{
    std::vector<bool> moves;
    for (const ModPlan& plan : Mods_GetPlans(game))
        moves.push_back(plan.NeedsMove());
    return moves;
}

// false if it was stopped before all was done
static bool MoveMods(u64 id, const std::function<bool()>& can_go_on)
{
    GameMods game;
    if (!Mods_Read(id, &game))
        return true;
    const std::vector<bool> before = FindMoves(game);
    std::vector<ModError> errors;
    const bool is_done = Mods_Move(game, &errors, can_go_on);
    const std::vector<bool> after = FindMoves(game);
    // an old error stays until that mod's files could be moved, the menu may have been closed since
    for (size_t i = 0; i < errors.size(); i++)
        if (errors[i] != ModError_None || (before[i] && !after[i]))
            SetError(id, game.Mods[i].Name, errors[i]);
    return is_done;
}

// false if nothing has to be moved now
static bool MoveWaiting()
{
    if (g_Waiting.empty())
        return false;
    u64 running = FindRunningGame(), asked_at = NowMs();
    const auto can_move = [&](u64 id) { return running != UnknownGame && id != running; };
    const auto game = std::find_if(g_Waiting.begin(), g_Waiting.end(), can_move);
    if (game == g_Waiting.end())
        return false;
    const u64 id = *game;
    // it can be started while its files move, that can take a while
    const auto can_go_on = [&]
    {
        if (NowMs() >= asked_at + AskMs)
        {
            running = FindRunningGame();
            asked_at = NowMs();
        }
        return can_move(id);
    };
    // what fails is tried again when the menu is opened
    if (MoveMods(id, can_go_on))
        g_Waiting.erase(game);
    return true;
}

// what should be shown can change meanwhile, and then it's done again
static void Read(u64 shown)
{
    Manager m = {};
    m.IsRead = true;
    m.Shown = shown;
    u64 pid = 0;
    m.Running = FindRunningGame(&pid);
    ReadLayeredFs(m);
    m.HasTooManyPatches = Overlay_OpenSdCard() && Mods_HasTooManyPatches();
    if (shown != 0)
    {
        m.CanRead = Mods_Read(shown, &m.Game);
        m.GameName = GetGameName(shown);
        for (const Mod& mod : m.Game.Mods)
        {
            const auto failure = std::find_if(g_ModErrors.begin(), g_ModErrors.end(), [&](const Failure& f) { return f.Id == shown && f.Name == mod.Name; });
            m.Errors.push_back(failure != g_ModErrors.end() ? failure->Error : ModError_None);
        }
        m.Plans = Mods_GetPlans(m.Game);
        m.PatchUses = CheckPatches(m, pid);
    }
    else
    {
        m.CanRead = Mods_FindGames(&m.Games);
        // only copies of patches are left, and those are about to go
        std::erase_if(m.Games, [](const GameEntry& game) { return game.CanRead && game.Count == 0 && !game.HasByHand; });
        for (const GameEntry& game : m.Games)
            m.GameNames.push_back(GetGameName(game.Id));
    }
    const bool needs_move = !m.Game.Strays.empty() || std::any_of(m.Plans.begin(), m.Plans.end(), [](const ModPlan& plan) { return plan.NeedsMove(); });
    mutexLock(&g_Lock);
    // opened again meanwhile, it can show another game then
    if (g_Changes.empty() && !g_WasOpened && GetNextShown() == shown)
    {
        if (g_Manager.Shown == shown)
        {
            m.DetailsOf = std::move(g_Manager.DetailsOf);
            m.HasDetails = g_Manager.HasDetails;
            m.Details = std::move(g_Manager.Details);
        }
        // mods can change while the menu is open. not with each read, or what fails would be tried forever
        if (needs_move && (!g_Manager.IsRead || g_Manager.Shown != shown))
            AddWaiting(shown);
        g_Manager = std::move(m);
        g_Next.reset();
        for (Failure& failure : g_ModErrors)
            failure.WasShown |= failure.Id == shown;
    }
    else
        g_NeedsRead = true;
    mutexUnlock(&g_Lock);
}

// the menu doesn't wait for this
static void ReadDetails()
{
    mutexLock(&g_Lock);
    const u64 id = g_Manager.Shown;
    const std::string name = g_Manager.DetailsOf;
    const auto mod = std::find_if(g_Manager.Game.Mods.begin(), g_Manager.Game.Mods.end(), [&](const Mod& mod) { return mod.Name == name; });
    const bool is_needed = g_Manager.IsRead && !g_Manager.HasDetails && g_Changes.empty() && mod != g_Manager.Game.Mods.end();
    // the rest can be large
    const Mod copy = is_needed ? Mod{ .Name = mod->Name, .IsByHand = mod->IsByHand } : Mod();
    mutexUnlock(&g_Lock);
    if (!is_needed)
        return;
    ModDetails details;
    Mods_ReadDetails(id, copy, &details);
    mutexLock(&g_Lock);
    if (g_Manager.Shown == id && g_Manager.DetailsOf == name)
    {
        g_Manager.Details = std::move(details);
        g_Manager.HasDetails = true;
    }
    mutexUnlock(&g_Lock);
}

static bool IsOpen() { return g_CalledAt != 0 && NowMs() <= g_CalledAt + ClosedMs; }

// returns how long to wait
static u64 RunOnce()
{
    mutexLock(&g_Lock);
    const bool was_opened = std::exchange(g_WasOpened, false), is_open = IsOpen();
    const std::vector<Change> changes = std::exchange(g_Changes, {});
    mutexUnlock(&g_Lock);

    if (was_opened)
    {
        // the others are from while the menu was closed
        std::erase_if(g_ModErrors, [](const Failure& failure) { return failure.WasShown; });
        FindWaiting();
        const u64 running = FindRunningGame();
        mutexLock(&g_Lock);
        g_Manager.Shown = running != UnknownGame ? running : 0;
        mutexUnlock(&g_Lock);
    }
    std::vector<u64> changed;
    for (const Change& change : changes)
        if (std::find(changed.begin(), changed.end(), change.Id) == changed.end())
            changed.push_back(change.Id);
    for (const u64 id : changed)
        Save(id, changes);
    const bool moved = MoveWaiting();

    mutexLock(&g_Lock);
    const bool needs_read = std::exchange(g_NeedsRead, false) || was_opened || moved || !changes.empty();
    const u64 shown = GetNextShown();
    mutexUnlock(&g_Lock);
    if (needs_read && is_open)
        Read(shown);
    if (is_open)
        ReadDetails();
    return moved ? 0 : is_open ? OpenPollMs : ClosedPollMs;
}

static void RunThread(void*)
{
    // the plugin may have no services yet, however long the console has been on. once the menu is open, it has
    const u64 safe_at = NowNs() + LogSafeNs;
    while (NowNs() < safe_at)
    {
        mutexLock(&g_Lock);
        const bool is_open = g_WasOpened;
        mutexUnlock(&g_Lock);
        if (is_open)
            break;
        svcSleepThread(ClosedPollMs * 1000000);
    }
    // what the last time didn't finish
    FindWaiting();
    while (true)
        svcSleepThread(RunOnce() * 1000000);
}

Result Manager_Start()
{
    mutexInit(&g_Lock);
    Result rc = threadCreate(&g_Thread, RunThread, nullptr, nullptr, StackSize, Priority, -2);
    if (R_FAILED(rc))
        return rc;
    rc = threadStart(&g_Thread);
    if (R_FAILED(rc))
        threadClose(&g_Thread);
    return rc;
}

void Manager_Open()
{
    mutexLock(&g_Lock);
    g_Manager = {};
    g_WasOpened = true;
    g_CalledAt = NowMs(); // or the thread doesn't read anything yet
    g_Next.reset();
    mutexUnlock(&g_Lock);
}

Manager& Manager_Lock()
{
    mutexLock(&g_Lock);
    if (g_Next && NowMs() >= g_NextAt + MaxWaitMs)
    {
        g_Manager.Shown = *std::exchange(g_Next, {});
        g_Manager.DetailsOf.clear();
        g_Manager.IsRead = false;
    }
    g_CalledAt = NowMs();
    return g_Manager;
}

void Manager_Unlock() { mutexUnlock(&g_Lock); }

void Manager_Show(u64 id)
{
    g_Next = id;
    g_NextAt = NowMs();
    g_NeedsRead = true;
}

void Manager_ShowDetails(const std::string& mod)
{
    g_Manager.DetailsOf = mod;
    g_Manager.HasDetails = false;
    g_Manager.Rivals.reset();
    g_DetailsAt = NowMs();
}

bool Manager_CanShowDetails() { return !g_Manager.DetailsOf.empty() && (g_Manager.HasDetails || NowMs() >= g_DetailsAt + MaxWaitMs); }

static void Add(Change change)
{
    change.Id = g_Manager.Shown;
    Apply(g_Manager.Game, change);
    g_Manager.Plans = Mods_GetPlans(g_Manager.Game);
    g_Manager.Rivals.reset();
    if (change.Type == Change_Order)
        g_Manager.Rows.reset();
    // what failed is tried again
    g_Manager.Errors.assign(g_Manager.Game.Mods.size(), ModError_None);
    g_Changes.push_back(std::move(change));
}

void Manager_SetWanted(const std::string& mod, bool wanted) { Add({ .Type = Change_Wanted, .Name = mod, .IsWanted = wanted }); }
void Manager_TurnAllOff() { Add({ .Type = Change_AllOff }); }
void Manager_TurnBackOn() { Add({ .Type = Change_TurnBackOn }); }
void Manager_UseSet(const ModSet& set) { Add({ .Type = Change_UseSet, .Names = set.Mods }); }
void Manager_RemoveSet(const std::string& set) { Add({ .Type = Change_RemoveSet, .Name = set }); }

// it goes right above or below the other one, so that as little as possible changes for the rest
void Manager_Swap(size_t mod, size_t other)
{
    std::vector<std::string> names;
    names.reserve(g_Manager.Game.Mods.size());
    for (const Mod& listed : g_Manager.Game.Mods)
        names.push_back(listed.Name);
    // the results of the patches move with their mods, until the thread reads them again
    const auto reorder = [&](auto first)
    {
        if (mod > other)
            std::rotate(first + other, first + mod, first + mod + 1);
        else
            std::rotate(first + mod, first + mod + 1, first + other + 1);
    };
    reorder(names.begin());
    reorder(g_Manager.PatchUses.begin());
    Add({ .Type = Change_Order, .Names = std::move(names) });
}

void Manager_AddSet()
{
    static constexpr size_t max_length = 60; // of the mod's name, the file's can't be too long
    const std::vector<ModSet>& sets = g_Manager.Game.Sets;
    std::vector<std::string> names = GetWanted(g_Manager.Game);
    // the first one in the menu
    std::string title = Shorten(*std::min_element(names.begin(), names.end(), ComesBefore), max_length);
    if (names.size() > 1)
        title += " + " + std::to_string(names.size() - 1) + " more";
    std::string name = title;
    for (int number = 2; std::any_of(sets.begin(), sets.end(), [&](const ModSet& set) { return IsSameName(set.Name, name); }); number++)
        name = title + " (" + std::to_string(number) + ")";
    Add({ .Type = Change_AddSet, .Name = std::move(name), .Names = std::move(names) });
}

bool Manager_IsSetOn(const ModSet& set)
{
    const std::vector<Mod>& mods = g_Manager.Game.Mods;
    return std::all_of(mods.begin(), mods.end(), [&](const Mod& mod) { return mod.IsWanted == HasName(set.Mods, mod.Name); });
}
