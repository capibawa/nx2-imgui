#include "running_game.h"
#include "nx2-imgui/overlay.h"

static constexpr int    AskTries = 10;
static constexpr s64    AskAgainNs = 10000000;
static constexpr Result NoProcess = MAKERESULT(15, 1);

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

u64 FindRunningGame(u64* out_pid)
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
        return R_SUCCEEDED(rc) ? GetGameId(program_id) : 0;
    }
    if (rc != last_error)
        Overlay_Log("can't find the running game: 0x%x", rc);
    last_error = rc;
    return UnknownGame;
}
