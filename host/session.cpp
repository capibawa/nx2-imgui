#include "session.h"
#include <string.h>

static constexpr size_t MessageSize = 0x100;
static constexpr u32 ControlCommand_GetPointerBufferSize = 3;

static void Parse(const HipcParsedRequest& request, Message* out)
{
    u8* base = (u8*)armGetTls();
    *out = {};
    out->Type = request.meta.type == CmifCommandType_Close ? MessageType_Close : MessageType_Other;

    // the first handle is for whoever gets the message
    for (u32 i = 0; i < request.meta.num_copy_handles; i++)
        if (i == 0)
            out->Attached = request.data.copy_handles[i];
        else
            svcCloseHandle(request.data.copy_handles[i]);
    for (u32 i = 0; i < request.meta.num_move_handles; i++)
        svcCloseHandle(request.data.move_handles[i]);

    const u8* start = (const u8*)cmifGetAlignedDataStart(request.data.data_words, base);
    const u8* end = (const u8*)(request.data.data_words + request.meta.num_data_words);
    CmifInHeader header;
    if (end > base + MessageSize || start + sizeof(header) > end)
        return;
    memcpy(&header, start, sizeof(header));
    if (header.magic != CMIF_IN_HEADER_MAGIC)
        return;
    out->Command = header.command_id;
    if (request.meta.type == CmifCommandType_Request || request.meta.type == CmifCommandType_RequestWithContext)
        out->Type = MessageType_Request;
    out->Size = end - start - sizeof(header);
    out->Size = out->Size < sizeof(out->Data) ? out->Size : sizeof(out->Data);
    memcpy(out->Data, start + sizeof(header), out->Size);
}

Result Session_Receive(const Handle* sessions, int count, u64 timeout_ns, int* out_index, Message* out)
{
    s32 index = -1;
    const Result rc = svcReplyAndReceive(&index, sessions, count, INVALID_HANDLE, timeout_ns);
    *out_index = index;
    if (R_FAILED(rc))
        return rc;
    const HipcParsedRequest request = hipcParseRequest(armGetTls());
    const u32 type = request.meta.type;
    Parse(request, out);
    // libounce asks this for each new session
    if ((type == CmifCommandType_Control || type == CmifCommandType_ControlWithContext) && out->Command == ControlCommand_GetPointerBufferSize)
    {
        const u16 none = 0;
        (void)Session_Reply(sessions[index], 0, &none, sizeof(none), INVALID_HANDLE);
    }
    else if (out->Type == MessageType_Other)
        (void)Session_Reply(sessions[index], MAKERESULT(Module_Libnx, LibnxError_BadInput), nullptr, 0, INVALID_HANDLE);
    return 0;
}

Result Session_Reply(Handle session, Result result, const void* data, size_t size, Handle attached)
{
    u8* base = (u8*)armGetTls();
    memset(base, 0, MessageSize);
    HipcMetadata meta = {};
    meta.num_data_words = (0x10 + sizeof(CmifOutHeader) + size + 3) / 4; // with room to align the header
    meta.num_copy_handles = attached != INVALID_HANDLE;
    const HipcRequest reply = hipcMakeRequest(base, meta);
    if (attached != INVALID_HANDLE)
        reply.copy_handles[0] = attached;
    u8* start = (u8*)cmifGetAlignedDataStart(reply.data_words, base);
    const CmifOutHeader header = { CMIF_OUT_HEADER_MAGIC, 0, result, 0 };
    memcpy(start, &header, sizeof(header));
    if (size > 0)
        memcpy(start + sizeof(header), data, size);
    s32 index = -1;
    // it waits for nothing after the reply, so this is a timeout
    const Result rc = svcReplyAndReceive(&index, nullptr, 0, session, 0);
    return rc == KERNELRESULT(TimedOut) ? 0 : rc;
}
