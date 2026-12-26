#include "cheats.h"
#include "clock.h"
#include "code_list.h"
#include "nx2-imgui/game.h"
#include "nx2-imgui/overlay.h"
#include <errno.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr u64 UpdateIntervalMs = 100, FindIntervalMs = 2000;
static constexpr int MaxFailures = 10; // in a row, until the helper counts as gone

static Cheats g_Cheats;
static u64    g_Pid, g_Address, g_UpdateAt;
static bool   g_NeedsSend;
static int    g_Failures;

static bool WriteCommand(Game& game)
{
    CheatCommand& command = g_Cheats.Command;
    const u64 address = g_Address + offsetof(CheatLink, Command);
    // odd while the rest changes
    command.Sequence |= 1;
    if (!game.Write(address, &command.Sequence, sizeof(command.Sequence)) || !game.Write(address, &command, sizeof(command)))
        return false;
    command.Sequence++;
    return game.Write(address, &command.Sequence, sizeof(command.Sequence));
}

static CheatsState Connect(Game& game)
{
    g_Address = game.Find(CheatMagic);
    if (g_Address == 0)
        return CheatsState_NoHelper;
    u32 version;
    if (!game.Read(g_Address + offsetof(CheatLink, Version), &version, sizeof(version)))
        return CheatsState_NoHelper;
    if (version != CheatVersion)
        return CheatsState_OldHelper;
    // it still knows what was frozen before the plugin was restarted. but don't lose what it didn't get yet
    if (!g_NeedsSend && !game.Read(g_Address + offsetof(CheatLink, Command), &g_Cheats.Command, sizeof(g_Cheats.Command)))
        return CheatsState_NoHelper;
    return CheatsState_Ready;
}

static CheatsState UpdateGame(Game& game)
{
    if (g_Cheats.State != CheatsState_Ready)
    {
        if (R_FAILED(svcGetInfo(&g_Cheats.ProgramId, InfoType_ProgramId, game.Process, 0)))
            return CheatsState_NoAccess;
        // others can be reached too, but kaihen only adds modules to these
        if (g_Cheats.ProgramId >> 56 != 0x04)
            return CheatsState_NoAccess;
        const CheatsState state = Connect(game);
        if (state != CheatsState_Ready)
            return state;
        if (!CodeList_Connect(game, g_Address, g_Cheats.ProgramId))
            return CheatsState_NoHelper;
    }
    CodeList_Update(game, g_Address);
    if (g_NeedsSend && WriteCommand(game))
        g_NeedsSend = false;
    // the game may have just closed
    if (!game.Read(g_Address + offsetof(CheatLink, Status), &g_Cheats.Status, sizeof(g_Cheats.Status)))
        return CheatsState_NoHelper;
    if (g_Cheats.Command.ViewAddress != 0 && !game.Read(g_Address + offsetof(CheatLink, View), &g_Cheats.View, sizeof(g_Cheats.View)))
        return CheatsState_NoHelper;
    return CheatsState_Ready;
}

Cheats& Cheats_Update(u64 pid)
{
    static Result last_error;
    const u64 now = NowMs();
    if (pid != g_Pid)
    {
        g_Cheats = {};
        g_Pid = pid;
        g_NeedsSend = false;
        g_UpdateAt = 0;
    }
    if (pid == 0 || now < g_UpdateAt)
        return g_Cheats;

    Game game;
    CheatsState state = CheatsState_NoAccess;
    const Result rc = game.Open(pid);
    if (R_SUCCEEDED(rc))
    {
        state = UpdateGame(game);
        game.Close();
        game.Disconnect();
    }
    else if (rc != last_error)
        Overlay_Log("can't reach the game: 0x%x", rc);
    last_error = rc;
    // it can work again the next time
    g_Failures = g_Cheats.State == CheatsState_Ready && state != CheatsState_Ready ? g_Failures + 1 : 0;
    if (g_Failures == 0 || g_Failures >= MaxFailures)
        g_Cheats.State = state;
    g_UpdateAt = now + (g_Cheats.State == CheatsState_Ready ? UpdateIntervalMs : FindIntervalMs);
    return g_Cheats;
}

void Cheats_Send()
{
    g_NeedsSend = true;
    g_UpdateAt = 0;
}

bool Cheats_IsSearching() { return g_Cheats.Command.SearchId != g_Cheats.Status.DoneId; }

u32 Cheats_GetValue(int edit)
{
    const CheatEdit& e = g_Cheats.Command.Edits[edit];
    return e.Frozen || e.WriteId != g_Cheats.Status.EditWriteIds[edit] ? e.Value : g_Cheats.Status.EditValues[edit];
}

bool Cheats_ParseValue(CheatType type, const char* text, u32* out)
{
    static constexpr s64 lowest[] = { 0, 0, INT32_MIN }, highest[] = { UINT8_MAX, UINT16_MAX, INT32_MAX };
    char* end;
    errno = 0;
    if (type == CheatType_Float)
    {
        const float value = strtof(text, &end);
        memcpy(out, &value, sizeof(value));
        return end != text && *end == 0 && isfinite(value);
    }
    const s64 value = strtoll(text, &end, 10);
    *out = (u32)value;
    return end != text && *end == 0 && errno == 0 && value >= lowest[type] && value <= highest[type];
}

void Cheats_FormatValue(CheatType type, u32 value, char* out, size_t size, int digits)
{
    if (type == CheatType_Float)
    {
        float number;
        memcpy(&number, &value, sizeof(number));
        snprintf(out, size, "%.*g", digits, number);
    }
    else if (type == CheatType_Int)
        snprintf(out, size, "%d", (s32)value);
    else
        snprintf(out, size, "%u", value);
}
