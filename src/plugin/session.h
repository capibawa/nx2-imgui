// the server side of the console's messages, libounce only has the client side
#pragma once
#include <switch.h>

enum MessageType
{
    MessageType_Request,
    MessageType_Close,
    MessageType_Other,
};

struct Message
{
    MessageType Type;
    u32         Command;
    u8          Data[0xC0];
    size_t      Size; // can be a few bytes too large
    Handle      Attached;
};

// waits for a message on one of the sessions. out_index is also set when that one was closed
Result Session_Receive(const Handle* sessions, int count, u64 timeout_ns, int* out_index, Message* out);

// each request needs one, but it can come later. attached is copied
Result Session_Reply(Handle session, Result result, const void* data, size_t size, Handle attached);
