#include "control.h"
#include "../common/clock.h"
#include <atomic>
#include <iterator>

// what hen sends, see kaihen/protocol.h. older versions of it don't have all of them
enum : u32
{
    HenCommand_CreateSession,
    HenCommand_RequestExit,
    HenCommand_Application,
};

static constexpr size_t StackSize = 0x4000;
static constexpr int Priority = 0x2C;
static constexpr int MaxNewSessions = 16;

// hen does nothing else until it has its answer, and the main thread can wait for services that
// wait for hen. so a thread that never waits for anything else answers
static Thread            g_Thread;
static Handle            g_Sessions[1 + MaxNewSessions]; // the one from hen, and those that didn't send anything yet
static int               g_SessionCount;
static void            (*g_OnFirstMessage)(Handle session, const Message& message);
static std::atomic<bool> g_IsStopped, g_IsExitRequested;
static std::atomic<u64>  g_LastGameChange;

static Result CreateSession(Handle* out_client)
{
    if (g_OnFirstMessage == nullptr)
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    if (g_SessionCount == std::ssize(g_Sessions))
        return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    const Result rc = svcCreateSession(&g_Sessions[g_SessionCount], out_client, false, 0);
    g_SessionCount += R_SUCCEEDED(rc);
    return rc;
}

static Handle TakeSession(int index)
{
    const Handle session = g_Sessions[index];
    g_Sessions[index] = g_Sessions[--g_SessionCount];
    return session;
}

static void HandleRequest(const Message& message)
{
    Handle client = INVALID_HANDLE;
    Result rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
    switch (message.Command)
    {
    case HenCommand_CreateSession: rc = CreateSession(&client); break;
    case HenCommand_RequestExit:   rc = 0; g_IsExitRequested = true; break;
    case HenCommand_Application:   rc = 0; g_LastGameChange = NowMs(); break; // it started or ended
    }
    (void)Session_Reply(g_Sessions[0], rc, nullptr, 0, client);
    if (client != INVALID_HANDLE)
        svcCloseHandle(client);
}

static void ControlThread(void*)
{
    while (!g_IsStopped)
    {
        Message message = {};
        int index = -1;
        const bool is_closed = R_FAILED(Session_Receive(g_Sessions, g_SessionCount, UINT64_MAX, &index, &message)) || message.Type == MessageType_Close;
        // hen is gone, or it's for Control_Stop
        if (is_closed && index <= 0)
            break;
        if (is_closed)
        {
            svcCloseHandle(TakeSession(index));
            continue;
        }
        if (message.Type == MessageType_Request && index > 0)
        {
            g_OnFirstMessage(TakeSession(index), message);
            continue;
        }
        if (message.Type == MessageType_Request)
            HandleRequest(message);
        if (message.Attached != INVALID_HANDLE)
            svcCloseHandle(message.Attached);
    }
}

Result Control_Start(Handle control, void (*on_first_message)(Handle session, const Message& message))
{
    g_Sessions[0] = control;
    g_SessionCount = 1;
    g_OnFirstMessage = on_first_message;
    g_IsStopped = g_IsExitRequested = false;
    g_LastGameChange = 0;
    Result rc = threadCreate(&g_Thread, ControlThread, nullptr, nullptr, StackSize, Priority, -2);
    if (R_FAILED(rc))
        return rc;
    rc = threadStart(&g_Thread);
    if (R_FAILED(rc))
        threadClose(&g_Thread);
    return rc;
}

void Control_Stop()
{
    g_IsStopped = true;
    svcCancelSynchronization(g_Thread.handle);
    threadWaitForExit(&g_Thread);
    threadClose(&g_Thread);
    while (g_SessionCount > 1)
        svcCloseHandle(TakeSession(1));
}

bool Control_IsExitRequested() { return g_IsExitRequested; }
u64 Control_GetLastGameChange() { return g_LastGameChange; }
