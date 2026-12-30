// moves a file between the sd card and a socket. a thread of its own uses the card and the caller the socket, with a
// ring buffer between them, so that neither waits for the other until it's full or empty
#pragma once
#include <stddef.h>
#include <switch.h>

// the same as the overlay has for drawing. with a higher one, the menu stutters while files are copied
static constexpr int ServerPriority = 59;

class Ring
{
public:
    struct Part
    {
        char*  Data;
        size_t Size;
    };

    Ring() = default;
    Ring(const Ring&) = delete;
    ~Ring() { Release(); }

    // gets the memory and the thread, or keeps them if it has that size already. a power of two
    bool   Prepare(size_t size);
    void   Release();

    // after Prepare. the card's thread starts to read right away. each one needs a Finish, and the file has to stay open until then
    void   StartReading(const FsFile& file, u64 position, u64 end);
    void   StartWriting(const FsFile& file, u64 position);
    // what the socket can send, or where it can receive to. the size is 0 if there was none for a moment.
    // false at the end of the file, or after an error of the card
    bool   Wait(Part* out);
    void   Advance(size_t size); // that much of the part was used
    // writes what is left. returns the first error of the card
    Result Finish();
    // of the socket in the file
    u64    GetPosition() const { return m_SocketAt; }

    // for something else while no file moves
    Part   GetMemory() const { return { m_Memory, m_Size / 4 }; }

private:
    enum Job
    {
        Job_None,
        Job_Read,
        Job_Write,     // only large pieces, more is coming
        Job_WriteRest,
        Job_Exit,
    };

    void Start(Job job, const FsFile& file, u64 position, u64 end);
    u64  GetPieceEnd() const;
    Part GetPart() const;
    void RunCard();

    char*   m_Memory = nullptr;
    size_t  m_Size = 0;
    Thread  m_Thread;
    Mutex   m_Lock;
    CondVar m_ForCard, m_ForSocket;
    // these need the lock. positions are those in the file, and what is at one is at the same place in the ring. so
    // both start at a page together
    Job     m_Job;
    bool    m_IsCardBusy;
    FsFile  m_File;
    u64     m_CardAt, m_SocketAt, m_End;
    Result  m_Error;
};
