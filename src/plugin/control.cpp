#include "control.h"
#include "session.h"
#include <atomic>

// what hen sends, see kaihen/protocol.h. older versions of it don't have all of them
enum : u32
{
    HenCommand_CreateSession,
    HenCommand_RequestExit,
    HenCommand_Application,
};

static constexpr size_t StackSize = 0x4000;
static constexpr int Priority = 0x2C;

// hen does nothing else until it has its answer, and the main thread can wait for services that
// wait for hen. so a thread that never waits for anything else answers
static Thread            g_Thread;
static Handle            g_Control;
static Result          (*g_CreateSession)(Handle* out_client);
static std::atomic<bool> g_IsStopped, g_IsExitRequested;

static void HandleRequest(const Message& message)
{
    Handle client = INVALID_HANDLE;
    Result rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
    switch (message.Command)
    {
    case HenCommand_CreateSession: rc = g_CreateSession != nullptr ? g_CreateSession(&client) : rc; break;
    case HenCommand_RequestExit:   rc = 0; g_IsExitRequested = true; break;
    case HenCommand_Application:   rc = 0; break; // a game started or ended
    }
    (void)Session_Reply(g_Control, rc, nullptr, 0, client);
    if (client != INVALID_HANDLE)
        svcCloseHandle(client);
}

static void ControlThread(void*)
{
    // fails when hen is gone, or in Control_Stop
    Message message;
    int index;
    while (!g_IsStopped && R_SUCCEEDED(Session_Receive(&g_Control, 1, UINT64_MAX, &index, &message)))
    {
        if (message.Type == MessageType_Close)
            break;
        if (message.Type == MessageType_Request)
            HandleRequest(message);
        if (message.Attached != INVALID_HANDLE)
            svcCloseHandle(message.Attached);
    }
}

Result Control_Start(Handle control, Result (*create_session)(Handle* out_client))
{
    g_Control = control;
    g_CreateSession = create_session;
    g_IsStopped = g_IsExitRequested = false;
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
}

bool Control_IsExitRequested() { return g_IsExitRequested; }
