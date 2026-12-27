#include "ring.h"
#include "heap.h"
#include <algorithm>
#include <malloc.h>
#include <stdlib.h>

static constexpr size_t MenuSize = 0x80000;    // has to stay free
static constexpr size_t MaxPartSize = 0x40000; // more never fits into a socket
static constexpr size_t StackSize = 0x4000;
static constexpr int    Priority = 0x2C;
static constexpr u64    WaitNs = 250000000;

bool Ring::Prepare(size_t size)
{
    if (m_Size == size)
        return true;
    Release();
    if (!Heap_HasRoom(size + MenuSize))
        return false;
    m_Memory = (char*)memalign(0x1000, size);
    if (m_Memory == nullptr)
        return false;
    mutexInit(&m_Lock);
    condvarInit(&m_ForCard);
    condvarInit(&m_ForSocket);
    m_Job = Job_None;
    m_IsCardBusy = false;
    if (R_SUCCEEDED(threadCreate(&m_Thread, [](void* ring) { ((Ring*)ring)->RunCard(); }, this, nullptr, StackSize, Priority, -2)))
    {
        if (R_SUCCEEDED(threadStart(&m_Thread)))
        {
            m_Size = size;
            return true;
        }
        threadClose(&m_Thread);
    }
    free(m_Memory);
    m_Memory = nullptr;
    return false;
}

void Ring::Release()
{
    if (m_Size == 0)
        return;
    mutexLock(&m_Lock);
    m_Job = Job_Exit;
    condvarWakeAll(&m_ForCard);
    mutexUnlock(&m_Lock);
    threadWaitForExit(&m_Thread);
    threadClose(&m_Thread);
    free(m_Memory);
    m_Memory = nullptr;
    m_Size = 0;
}

void Ring::Start(Job job, const FsFile& file, u64 position, u64 end)
{
    mutexLock(&m_Lock);
    m_Job = job;
    m_File = file;
    m_CardAt = m_SocketAt = position;
    m_End = end;
    m_Error = 0;
    condvarWakeAll(&m_ForCard);
    mutexUnlock(&m_Lock);
}

void Ring::StartReading(const FsFile& file, u64 position, u64 end) { Start(Job_Read, file, position, end); }
void Ring::StartWriting(const FsFile& file, u64 position) { Start(Job_Write, file, position, UINT64_MAX); }

// where the card's next piece ends. pieces have one or two quarters of the ring and start at multiples of one, except
// for the first and the last. it's where the card is if there isn't enough for one yet
u64 Ring::GetPieceEnd() const
{
    if (m_Job == Job_None || m_Job == Job_Exit || R_FAILED(m_Error))
        return m_CardAt;
    const u64 limit = m_Job == Job_Read ? std::min(m_SocketAt + m_Size, m_End) : m_SocketAt;
    const u64 quarter = m_Size / 4, ring_end = (m_CardAt / m_Size + 1) * m_Size;
    const u64 end = std::min({ limit, (m_CardAt / quarter + 2) * quarter, ring_end });
    return m_Job == Job_WriteRest || end == m_End ? end : std::max(end / quarter * quarter, m_CardAt);
}

// for the thread
void Ring::RunCard()
{
    mutexLock(&m_Lock);
    while (m_Job != Job_Exit)
    {
        const u64 start = m_CardAt, size = GetPieceEnd() - start;
        if (size == 0)
        {
            condvarWait(&m_ForCard, &m_Lock);
            continue;
        }
        char* const data = m_Memory + start % m_Size;
        const bool reads = m_Job == Job_Read;
        m_IsCardBusy = true;
        mutexUnlock(&m_Lock);
        u64 done = size;
        const Result rc = reads ? fsFileRead(&m_File, start, data, size, FsReadOption_None, &done) : fsFileWrite(&m_File, start, data, size, FsWriteOption_None);
        mutexLock(&m_Lock);
        m_IsCardBusy = false;
        m_Error = rc;
        if (R_SUCCEEDED(rc))
            m_CardAt += done;
        if (done < size) // the file got shorter
            m_End = m_CardAt;
        condvarWakeAll(&m_ForSocket);
    }
    mutexUnlock(&m_Lock);
}

Ring::Part Ring::GetPart() const
{
    const u64 end = m_Job == Job_Read ? m_CardAt : m_CardAt + m_Size;
    const size_t start = m_SocketAt % m_Size;
    return { m_Memory + start, std::min({ (size_t)(end - m_SocketAt), m_Size - start, MaxPartSize }) };
}

bool Ring::Wait(Part* out)
{
    mutexLock(&m_Lock);
    const auto is_over = [&] { return m_SocketAt == m_End || R_FAILED(m_Error); };
    if (GetPart().Size == 0 && !is_over())
        condvarWaitTimeout(&m_ForSocket, &m_Lock, WaitNs);
    *out = GetPart();
    const bool goes_on = !is_over();
    mutexUnlock(&m_Lock);
    return goes_on;
}

void Ring::Advance(size_t size)
{
    mutexLock(&m_Lock);
    m_SocketAt += size;
    if (!m_IsCardBusy && GetPieceEnd() != m_CardAt)
        condvarWakeAll(&m_ForCard);
    mutexUnlock(&m_Lock);
}

Result Ring::Finish()
{
    mutexLock(&m_Lock);
    m_Job = m_Job == Job_Write ? Job_WriteRest : Job_None;
    condvarWakeAll(&m_ForCard);
    while (m_IsCardBusy || GetPieceEnd() != m_CardAt)
        condvarWait(&m_ForSocket, &m_Lock);
    m_Job = Job_None;
    const Result rc = m_Error;
    mutexUnlock(&m_Lock);
    return rc;
}
