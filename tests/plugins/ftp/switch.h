// the parts of libounce that the ftp server uses, with real threads. the sd card is a folder on the pc
#pragma once
#include <atomic>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <string>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t   s8;
typedef int32_t  s32;
typedef int64_t  s64;
typedef u32      Result;

#define R_FAILED(rc)     ((rc) != 0)
#define R_SUCCEEDED(rc)  ((rc) == 0)
#define MAKERESULT(m, d) ((m) | (d) << 9)

// what the test changes
struct FakeConsole
{
    std::string         SdCard;
    std::atomic<u64>    ExtraNs;
    std::atomic<u32>    Address;
    std::atomic<Result> ReadError, WriteError, SocketError, ThreadError, TimeError;
    std::atomic<u32>    WriteWaitMs;
    std::atomic<int>    OpenSockets, OpenFiles, Threads, OpenTimes, TimeCalls;
};
inline FakeConsole g_Console;

// ---- threads

struct Mutex { pthread_mutex_t Real = PTHREAD_MUTEX_INITIALIZER; };
struct CondVar { pthread_cond_t Real = PTHREAD_COND_INITIALIZER; };
struct Thread { pthread_t Real; void (*Entry)(void*); void* Arg; };
typedef void (*ThreadFunc)(void*);

inline void mutexInit(Mutex*) {}
inline void mutexLock(Mutex* m) { pthread_mutex_lock(&m->Real); }
inline void mutexUnlock(Mutex* m) { pthread_mutex_unlock(&m->Real); }
inline void condvarInit(CondVar*) {}
inline Result condvarWait(CondVar* c, Mutex* m) { return pthread_cond_wait(&c->Real, &m->Real); }
inline Result condvarWaitTimeout(CondVar* c, Mutex* m, u64 ns)
{
    timespec end;
    clock_gettime(CLOCK_REALTIME, &end);
    ns += end.tv_nsec;
    end.tv_sec += ns / 1000000000;
    end.tv_nsec = ns % 1000000000;
    return pthread_cond_timedwait(&c->Real, &m->Real, &end);
}
inline Result condvarWakeAll(CondVar* c) { return pthread_cond_broadcast(&c->Real); }
inline Result threadCreate(Thread* t, ThreadFunc entry, void* arg, void*, size_t, int, int)
{
    if (g_Console.ThreadError != 0)
        return g_Console.ThreadError;
    t->Entry = entry;
    t->Arg = arg;
    g_Console.Threads++;
    return 0;
}
inline Result threadStart(Thread* t)
{
    // t can be gone before the thread has read it
    struct Start { ThreadFunc Entry; void* Arg; };
    return pthread_create(&t->Real, nullptr, [](void* p) -> void*
    {
        const Start start = *(Start*)p;
        delete (Start*)p;
        start.Entry(start.Arg);
        return nullptr;
    }, new Start{ t->Entry, t->Arg });
}
inline Result threadWaitForExit(Thread* t) { return pthread_join(t->Real, nullptr); }
inline Result threadClose(Thread*) { g_Console.Threads--; return 0; }
inline void svcSleepThread(s64 ns) { usleep(ns / 1000); }
inline u64 armGetSystemTick()
{
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1000000000ull + now.tv_nsec + g_Console.ExtraNs;
}
inline u64 armTicksToNs(u64 tick) { return tick; }

// ---- time. two hours before utc, and one in the summer of 2026

static constexpr u64 SummerEnd = 1792890000; // 2026-10-25 01:00

struct TimeCalendarTime { u16 year; u8 month, day, hour, minute, second; };
inline Result timeInitialize()
{
    if (g_Console.TimeError != 0)
        return g_Console.TimeError;
    g_Console.OpenTimes++;
    return 0;
}
inline void timeExit() { g_Console.OpenTimes--; }
inline Result timeToPosixTimeWithMyRule(const TimeCalendarTime* time, u64* out, s32, s32* count)
{
    tm utc = {};
    utc.tm_year = time->year - 1900;
    utc.tm_mon = time->month - 1;
    utc.tm_mday = time->day;
    utc.tm_hour = time->hour;
    utc.tm_min = time->minute;
    utc.tm_sec = time->second;
    if (g_Console.OpenTimes <= 0)
        return 1;
    const u64 local = timegm(&utc);
    *out = local + (local < SummerEnd ? 3600 : 7200);
    g_Console.TimeCalls++;
    *count = 1;
    return 0;
}

// ---- sockets

enum { BsdServiceType_Auto = 3 };
struct SocketInitConfig
{
    u32 tcp_tx_buf_size, tcp_rx_buf_size, tcp_tx_buf_max_size, tcp_rx_buf_max_size;
    u32 sb_efficiency, num_bsd_sessions;
    int bsd_service_type;
};
inline Result socketInitialize(const SocketInitConfig*)
{
    if (g_Console.SocketError != 0)
        return g_Console.SocketError;
    g_Console.OpenSockets++;
    return 0;
}
inline void socketExit() { g_Console.OpenSockets--; }
#define gethostid() ((long)g_Console.Address)
// after its timeout, linux returns what is there. the console doesn't if it's less than SO_RCVLOWAT
inline ssize_t FakeRecv(int fd, void* out, size_t size, int flags)
{
    int least = 1;
    socklen_t option_size = sizeof(least);
    getsockopt(fd, SOL_SOCKET, SO_RCVLOWAT, &least, &option_size);
    if (flags == 0 && least > 1)
    {
        const ssize_t count = recv(fd, out, size, MSG_PEEK);
        pollfd end = { fd, POLLRDHUP, 0 };
        if (count > 0 && count < least && (size_t)count < size && poll(&end, 1, 0) == 0)
        {
            errno = EAGAIN;
            return -1;
        }
    }
    return recv(fd, out, size, flags);
}
#define recv FakeRecv

// ---- files

#define FS_MAX_PATH 0x301
enum FsDirEntryType { FsDirEntryType_Dir, FsDirEntryType_File };
enum { FsOpenMode_Read = 1, FsOpenMode_Write = 2, FsOpenMode_Append = 4 };
enum { FsDirOpenMode_ReadDirs = 1, FsDirOpenMode_ReadFiles = 2 };
enum { FsReadOption_None = 0, FsWriteOption_None = 0 };
struct FsFileSystem {};
struct FsFile { int Real; };
struct FsDir { DIR* Real; std::string Path; };
struct FsDirectoryEntry { char name[FS_MAX_PATH]; s8 type; s64 file_size; };
struct FsTimeStampRaw { u64 created, modified, accessed; u8 is_valid; };

inline Result FakeFsResult(bool ok)
{
    if (ok)
        return 0;
    switch (errno)
    {
    case ENOENT:
    case ENOTDIR:   return MAKERESULT(2, 1);
    case EEXIST:    return MAKERESULT(2, 2);
    case ENOTEMPTY: return MAKERESULT(2, 8);
    default:        return MAKERESULT(2, 6000);
    }
}
// reads all of it, like the real one
inline std::string FakeFsPath(const char* path) { return g_Console.SdCard + std::string(path, FS_MAX_PATH).c_str(); }

inline FsFileSystem* fsdevGetDeviceFileSystem(const char*) { static FsFileSystem sd; return &sd; }
inline Result fsdevGetLastResult() { return 0; }
inline Result fsFsGetEntryType(FsFileSystem*, const char* path, FsDirEntryType* out)
{
    if (strchr(path, ':') != nullptr)
        return MAKERESULT(2, 6004);
    struct stat info;
    const bool ok = stat(FakeFsPath(path).c_str(), &info) == 0;
    if (ok)
        *out = S_ISDIR(info.st_mode) ? FsDirEntryType_Dir : FsDirEntryType_File;
    return FakeFsResult(ok);
}
inline Result fsFsOpenFile(FsFileSystem* fs, const char* path, u32 mode, FsFile* out)
{
    FsDirEntryType type;
    if (const Result rc = fsFsGetEntryType(fs, path, &type); R_FAILED(rc) || type != FsDirEntryType_File)
        return MAKERESULT(2, 1);
    out->Real = open(FakeFsPath(path).c_str(), (mode & FsOpenMode_Write) != 0 ? O_RDWR : O_RDONLY);
    g_Console.OpenFiles += out->Real >= 0;
    return FakeFsResult(out->Real >= 0);
}
inline Result fsFsCreateFile(FsFileSystem*, const char* path, s64, u32)
{
    if (strchr(path, ':') != nullptr)
        return MAKERESULT(2, 6004);
    const int file = open(FakeFsPath(path).c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    return file >= 0 ? FakeFsResult(close(file) == 0) : FakeFsResult(false);
}
inline Result fsFsDeleteFile(FsFileSystem*, const char* path)
{
    struct stat info;
    const std::string real = FakeFsPath(path);
    if (stat(real.c_str(), &info) != 0 || S_ISDIR(info.st_mode))
        return MAKERESULT(2, 1);
    return FakeFsResult(unlink(real.c_str()) == 0);
}
inline Result fsFsCreateDirectory(FsFileSystem*, const char* path) { return FakeFsResult(mkdir(FakeFsPath(path).c_str(), 0700) == 0); }
inline Result fsFsDeleteDirectory(FsFileSystem*, const char* path) { return FakeFsResult(rmdir(FakeFsPath(path).c_str()) == 0); }
// it never replaces anything
inline Result FakeFsRename(const char* from, const char* to)
{
    struct stat info;
    if (stat(FakeFsPath(to).c_str(), &info) == 0)
        return MAKERESULT(2, 2);
    return FakeFsResult(rename(FakeFsPath(from).c_str(), FakeFsPath(to).c_str()) == 0);
}
inline Result fsFsRenameFile(FsFileSystem*, const char* from, const char* to) { return FakeFsRename(from, to); }
inline Result fsFsRenameDirectory(FsFileSystem*, const char* from, const char* to) { return FakeFsRename(from, to); }
inline Result fsFsCommit(FsFileSystem*) { return 0; }
inline Result fsFsGetFileTimeStampRaw(FsFileSystem*, const char* path, FsTimeStampRaw* out)
{
    struct stat info;
    const bool ok = stat(FakeFsPath(path).c_str(), &info) == 0 && !S_ISDIR(info.st_mode);
    if (ok)
        *out = { (u64)info.st_ctime, (u64)info.st_mtime, (u64)info.st_atime, 1 };
    return FakeFsResult(ok);
}
inline Result fsFileGetSize(FsFile* f, s64* out)
{
    struct stat info;
    const bool ok = fstat(f->Real, &info) == 0;
    *out = ok ? info.st_size : 0;
    return FakeFsResult(ok);
}
inline Result fsFileSetSize(FsFile* f, s64 size) { return FakeFsResult(ftruncate(f->Real, size) == 0); }
inline Result fsFileRead(FsFile* f, s64 offset, void* out, u64 size, u32, u64* read)
{
    if (g_Console.ReadError != 0)
        return g_Console.ReadError;
    const ssize_t count = pread(f->Real, out, size, offset);
    *read = count > 0 ? count : 0;
    return FakeFsResult(count >= 0);
}
inline Result fsFileWrite(FsFile* f, s64 offset, const void* data, u64 size, u32)
{
    usleep(g_Console.WriteWaitMs * 1000);
    if (g_Console.WriteError != 0)
        return g_Console.WriteError;
    return FakeFsResult(pwrite(f->Real, data, size, offset) == (ssize_t)size);
}
inline Result fsFileFlush(FsFile*) { return 0; }
inline void fsFileClose(FsFile* f) { close(f->Real); g_Console.OpenFiles--; }
inline Result fsFsOpenDirectory(FsFileSystem*, const char* path, u32, FsDir* out)
{
    out->Path = FakeFsPath(path);
    out->Real = opendir(out->Path.c_str());
    g_Console.OpenFiles += out->Real != nullptr;
    return FakeFsResult(out->Real != nullptr);
}
inline Result fsDirRead(FsDir* d, s64* out_count, size_t max, FsDirectoryEntry* out)
{
    *out_count = 0;
    while (*out_count < (s64)max)
    {
        const dirent* entry = readdir(d->Real);
        if (entry == nullptr)
            break;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;
        struct stat info = {};
        stat((d->Path + '/' + entry->d_name).c_str(), &info);
        FsDirectoryEntry& to = out[(*out_count)++];
        to = {};
        strncpy(to.name, entry->d_name, sizeof(to.name) - 1);
        to.type = S_ISDIR(info.st_mode) ? FsDirEntryType_Dir : FsDirEntryType_File;
        to.file_size = S_ISDIR(info.st_mode) ? 0 : info.st_size;
    }
    return 0;
}
inline void fsDirClose(FsDir* d) { closedir(d->Real); g_Console.OpenFiles--; }
