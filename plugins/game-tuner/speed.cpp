#include "speed.h"
#include "clock.h"
#include "../fps/frame_counter.h"
#include "modules.h"
#include "nx2-imgui/game.h"
#include "nx2-imgui/overlay.h"
#include <stddef.h>

static constexpr u64 UpdateIntervalMs = 250, FindIntervalMs = 2000, FirstFrameMs = 30000;
static constexpr int MaxFailures = 10; // in a row, until the module counts as gone
static constexpr int StopTries = 10;
static constexpr s64 StopWaitNs = 100000000;

static Speed g_Speed;
static u64   g_Pid, g_Address, g_UpdateAt;
static bool  g_NeedsSend, g_NeedsPatch; // the game doesn't have it yet
static int   g_Failures;
static u64   g_WaitsSince; // for the first frame
static u64   g_FindSaltAt;
static bool  g_HasSalt;

static SpeedState Connect(Game& game)
{
    g_Address = game.Find(SpeedMagic);
    u32 version;
    if (g_Address == 0 || !game.Read(g_Address + offsetof(SpeedLink, Version), &version, sizeof(version)))
        return SpeedState_NoModule;
    if (version != SpeedVersion)
        return SpeedState_OldModule;
    // the game can still have another speed if the plugin crashed
    if (!g_NeedsSend)
    {
        if (!game.Read(g_Address + offsetof(SpeedLink, Command), &g_Speed.Command, sizeof(g_Speed.Command)))
            return SpeedState_NoModule;
        g_Speed.FrameRate = g_Speed.Command.FrameRate;
    }
    return SpeedState_Ready;
}

// if its module starts first, ours doesn't notice it, but never sees a frame. our own counter has no resolution
static bool FindLiteSalt(Game& game)
{
    const u64 address = game.Find(FpsMagic);
    u32 resolution;
    return address != 0 && game.Read(address + offsetof(FrameCounter, ResolutionOffset), &resolution, sizeof(resolution)) && resolution != 0;
}

// the one that the game can have, also for its patch. without frames, nothing would hold the game at it
static FrameRate GetUsedFrameRate()
{
    const SpeedStatus& status = g_Speed.Status;
    if (status.HasOtherCounter || status.FrameCount == 0)
        return FrameRate_Own;
    return LimitFrameRate((FrameRate)g_Speed.FrameRate, !Overlay_GetStatus().Handheld || status.IsOnTv || status.IsWithoutNvn);
}

static SpeedState UpdateGame(Game& game)
{
    if (g_Speed.ProgramId == 0)
    {
        if (R_FAILED(svcGetInfo(&g_Speed.ProgramId, InfoType_ProgramId, game.Process, 0)))
            return SpeedState_NoAccess;
        g_Speed.IsOn = Modules_IsOn(g_Speed.ProgramId);
    }
    if (g_Speed.State != SpeedState_Ready)
    {
        if (!g_Speed.IsOn)
            return SpeedState_NoModule;
        if (const SpeedState state = Connect(game); state != SpeedState_Ready)
            return state;
    }
    // the game may have just closed
    if (!game.Read(g_Address + offsetof(SpeedLink, Status), &g_Speed.Status, sizeof(g_Speed.Status)))
        return SpeedState_NoModule;
    if (g_Speed.Status.FrameCount == 0)
    {
        if (NowMs() >= g_FindSaltAt)
        {
            g_HasSalt = FindLiteSalt(game);
            g_FindSaltAt = NowMs() + FindIntervalMs;
        }
        g_Speed.Status.HasOtherCounter |= g_HasSalt;
    }
    const FrameRate rate = GetUsedFrameRate();
    if (g_Speed.Command.FrameRate != rate)
    {
        g_Speed.Command.FrameRate = rate;
        g_NeedsSend = true;
    }
    if (g_NeedsSend && !game.Write(g_Address + offsetof(SpeedLink, Command), &g_Speed.Command, sizeof(g_Speed.Command)))
        return SpeedState_NoModule;
    g_NeedsSend = false;
    Patches_FindGame(game);
    g_NeedsPatch = !Patches_Apply(game, rate);
    return SpeedState_Ready;
}

Speed& Speed_Update(u64 pid)
{
    static Result last_error;
    const u64 now = NowMs();
    if (pid != g_Pid)
    {
        g_Speed = {};
        g_Pid = pid;
        g_NeedsSend = g_NeedsPatch = g_HasSalt = false;
        g_FindSaltAt = 0;
        g_WaitsSince = now;
        g_UpdateAt = 0;
        Patches_Reset();
    }
    if (pid == 0 || now < g_UpdateAt)
        return g_Speed;

    Game game;
    SpeedState state = SpeedState_NoAccess;
    const Result rc = game.Open(pid);
    if (R_SUCCEEDED(rc))
    {
        state = UpdateGame(game);
        game.Close();
        game.Disconnect();
        Patches_UseSdCard();
        g_Speed.Patch = Patches_GetState();
    }
    else if (rc != last_error)
        Overlay_Log("can't reach the game: 0x%x", rc);
    last_error = rc;
    // it can work again the next time
    g_Failures = g_Speed.State == SpeedState_Ready && state != SpeedState_Ready ? g_Failures + 1 : 0;
    if (g_Failures == 0 || g_Failures >= MaxFailures)
        g_Speed.State = state;
    if (g_Speed.State != SpeedState_Ready || g_Speed.Status.FrameCount != 0)
        g_WaitsSince = now;
    g_Speed.HasNoFrames = now - g_WaitsSince >= FirstFrameMs;
    g_UpdateAt = now + (g_Speed.State == SpeedState_Ready ? UpdateIntervalMs : FindIntervalMs);
    return g_Speed;
}

void Speed_Send()
{
    g_NeedsSend = true;
    g_UpdateAt = 0;
}

static void SetNormal()
{
    g_Speed.Command.Percent = SpeedNormal;
    g_Speed.Command.IsPaused = false;
    g_Speed.FrameRate = FrameRate_Own;
    if (g_Speed.State == SpeedState_Ready)
        Speed_Send();
}

bool Speed_SetOn(bool is_on)
{
    if (!Modules_SetOn(g_Speed.ProgramId, is_on, SpeedModule))
        return false;
    g_Speed.IsOn = is_on;
    if (!is_on)
        SetNormal();
    g_UpdateAt = 0; // the game can still have it from before
    return true;
}

void Speed_Stop()
{
    const bool is_normal = g_Speed.Command.Percent == SpeedNormal && !g_Speed.Command.IsPaused && g_Speed.Command.FrameRate == FrameRate_Own;
    if (is_normal && !g_NeedsSend && !g_NeedsPatch)
        return;
    SetNormal();
    // nobody else can wake up a paused game, and all plugins stop at once when kaihen restarts. it only lets a few open the game
    for (int i = 0; i < StopTries && (g_NeedsSend || g_NeedsPatch); i++)
    {
        if (i > 0)
            svcSleepThread(StopWaitNs);
        g_UpdateAt = 0;
        Speed_Update(g_Pid);
    }
    if (g_NeedsSend || g_NeedsPatch)
        Overlay_Log("can't bring back the normal speed");
}
