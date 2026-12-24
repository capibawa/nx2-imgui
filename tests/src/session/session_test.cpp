// checks the server side of the messages against libounce's client side

#include "session.h"
#include "../../check.h"
#include <random>
#include <string.h>

static constexpr Handle ClientSession = 5;

alignas(16) static u8 g_Tls[0x200];
static u8   g_Request[0x100], g_Reply[0x100];
static int  g_Replies, g_Closed;

void* armGetTls() { return g_Tls; }
Result svcCloseHandle(Handle) { g_Closed++; return 0; }
Result svcReplyAndReceive(s32* index, const Handle*, s32, Handle reply_target, u64)
{
    if (reply_target != INVALID_HANDLE)
    {
        memcpy(g_Reply, g_Tls, sizeof(g_Reply));
        g_Replies++;
        return KERNELRESULT(TimedOut);
    }
    memcpy(g_Tls, g_Request, sizeof(g_Request));
    *index = 0;
    return 0;
}

static Message Receive()
{
    Message message;
    int index = -1;
    g_Replies = g_Closed = 0;
    Check(Session_Receive(&ClientSession, 1, 0, &index, &message) == 0 && index == 0, "a message arrives");
    return message;
}

static Message Request(u32 command, const void* data, u32 size, Handle attached = INVALID_HANDLE)
{
    memset(g_Tls, 0, sizeof(g_Tls));
    CmifRequestFormat format = {};
    format.request_id = command;
    format.data_size = size;
    format.num_handles = attached != INVALID_HANDLE;
    CmifRequest request = cmifMakeRequest(g_Tls, format);
    if (size != 0)
        memcpy(request.data, data, size);
    if (attached != INVALID_HANDLE)
        cmifRequestHandle(&request, attached);
    memcpy(g_Request, g_Tls, sizeof(g_Request));
    return Receive();
}

static Result ReadReply(CmifResponse* out, u32 size)
{
    memcpy(g_Tls, g_Reply, sizeof(g_Reply));
    return cmifParseResponse(out, g_Tls, false, size);
}

int main()
{
    u8 data[0xC0];
    for (size_t i = 0; i < sizeof(data); i++)
        data[i] = (u8)(i * 7 + 1);

    Message message = Request(3, data, 44, 77);
    Check(message.Type == MessageType_Request && message.Command == 3 && message.Size >= 44 && memcmp(message.Data, data, 44) == 0, "a request with data");
    Check(message.Attached == 77 && g_Closed == 0 && g_Replies == 0, "its handle belongs to the receiver, and it isn't answered yet");
    message = Request(1, nullptr, 0);
    Check(message.Type == MessageType_Request && message.Command == 1 && message.Attached == INVALID_HANDLE, "a request without data");

    CmifResponse response;
    Session_Reply(ClientSession, 0, data, sizeof(data), INVALID_HANDLE);
    Check(ReadReply(&response, sizeof(data)) == 0 && memcmp(response.data, data, sizeof(data)) == 0 && (u8*)response.data + sizeof(data) <= g_Tls + 0x100, "the largest reply fits");
    Session_Reply(ClientSession, 0, nullptr, 0, 99);
    Check(ReadReply(&response, 0) == 0 && response.copy_handles[0] == 99, "a reply with a handle");
    Session_Reply(ClientSession, 0x1234, nullptr, 0, INVALID_HANDLE);
    Check(ReadReply(&response, 0) == 0x1234, "a reply with an error");

    memset(g_Tls, 0, sizeof(g_Tls));
    cmifMakeControlRequest(g_Tls, 3, 0);
    memcpy(g_Request, g_Tls, sizeof(g_Request));
    message = Receive();
    Check(message.Type == MessageType_Other && g_Replies == 1 && ReadReply(&response, sizeof(u16)) == 0 && *(u16*)response.data == 0, "libounce's question about buffers is answered");
    memset(g_Tls, 0, sizeof(g_Tls));
    cmifMakeCloseRequest(g_Tls, 0);
    memcpy(g_Request, g_Tls, sizeof(g_Request));
    Check(Receive().Type == MessageType_Close && g_Replies == 0, "a session that is closed");

    // the sanitizers stop the test if it reads too far
    std::mt19937 random(1);
    for (int i = 0; i < 100000; i++)
    {
        for (u8& byte : g_Request)
            byte = (u8)random();
        g_Request[8] &= ~1; // no process id, libounce reads it from an odd address
        int index;
        Session_Receive(&ClientSession, 1, 0, &index, &message);
    }
    Check(true, "random messages do no harm");
    return CheckResult();
}
