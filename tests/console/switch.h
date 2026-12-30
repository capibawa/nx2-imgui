// the parts of libounce that the overlay and the plugins use, faked in the tests
#pragma once
#include <semaphore>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t   s8;
typedef int32_t  s32;
typedef int64_t  s64;
typedef u32      Result;
typedef u32      Handle;

#define NX_PACKED          __attribute__((packed))
#define R_FAILED(rc)       ((rc) != 0)
#define R_SUCCEEDED(rc)    ((rc) == 0)
#define MAKERESULT(m, d)   ((m) | (d) << 9)
#define KERNELRESULT(d)    MAKERESULT(1, KernelError_##d)
#define INVALID_HANDLE     0
#define CUR_PROCESS_HANDLE 0xFFFF8001
#define CUR_THREAD_HANDLE  0xFFFF8000
#define JOYSTICK_MAX       0x7FFF

enum { Module_Libnx = 345, Module_LibnxNvidia = 348, LibnxError_OutOfMemory = 2, LibnxError_NotFound = 9, LibnxError_BadInput = 11, LibnxError_HeapAllocFailed = 15, LibnxError_IncompatSysVer = 37 };
enum { KernelError_TimedOut = 117, KernelError_Cancelled = 118, KernelError_ConnectionClosed = 123 };
enum { AppletType_None = -2 };
enum : u64
{
    HidNpadButton_A      = 1 << 0,
    HidNpadButton_B      = 1 << 1,
    HidNpadButton_X      = 1 << 2,
    HidNpadButton_Y      = 1 << 3,
    HidNpadButton_StickL = 1 << 4,
    HidNpadButton_StickR = 1 << 5,
    HidNpadButton_L      = 1 << 6,
    HidNpadButton_R      = 1 << 7,
    HidNpadButton_ZL     = 1 << 8,
    HidNpadButton_ZR     = 1 << 9,
    HidNpadButton_Plus   = 1 << 10,
    HidNpadButton_Minus  = 1 << 11,
    HidNpadButton_Left   = 1 << 12,
    HidNpadButton_Up     = 1 << 13,
    HidNpadButton_Right  = 1 << 14,
    HidNpadButton_Down   = 1 << 15,
};
enum { MemType_CodeStatic = 3, MemType_CodeMutable = 4, MemType_Heap = 5, MemType_SharedMem = 6, MemType_ModuleCodeMutable = 9, MemAttr_IsUncached = 8, Perm_None = 0, Perm_R = 1, Perm_W = 2, Perm_Rw = 3, Perm_X = 4, Perm_Rx = 5 };
enum
{
    InfoType_CoreMask           = 0,
    InfoType_PriorityMask       = 1,
    InfoType_AliasRegionAddress = 2,
    InfoType_AliasRegionSize    = 3,
    InfoType_HeapRegionAddress  = 4,
    InfoType_HeapRegionSize     = 5,
    InfoType_TotalMemorySize    = 6,
    InfoType_UsedMemorySize     = 7,
    InfoType_IdleTickCount      = 10,
    InfoType_AslrRegionAddress  = 12,
    InfoType_StackRegionAddress = 14,
    InfoType_StackRegionSize    = 15,
    InfoType_ProgramId          = 18,
};
struct HidAnalogStickState { s32 x, y; };
enum { HidNpadIdType_Handheld = 0x20, HidNpadAttribute_IsConnected = 1 };
struct HidNpadCommonState
{
    u64                 sampling_number, buttons;
    HidAnalogStickState analog_stick_l, analog_stick_r;
    u32                 attributes, reserved;
};
struct HidNpadCommonLifo
{
    struct { u64 tail, count; } header;
    struct { HidNpadCommonState state; } storage[17];
};
struct HidNpadInternalState { HidNpadCommonLifo full_key_lifo, handheld_lifo, joy_dual_lifo, joy_left_lifo, joy_right_lifo; };
struct HidSharedMemory { struct { struct { HidNpadInternalState internal_state; } entries[10]; } npad; };
struct HidTouchState
{
    u64 delta_time;
    u32 attributes, finger_id, x, y, diameter_x, diameter_y, rotation_angle, reserved;
};
struct HidTouchScreenState
{
    u64           sampling_number;
    s32           count;
    u32           reserved;
    HidTouchState touches[16];
};
enum { HidGestureType_Idle = 0, HidGestureType_Tap = 5 };
struct HidGestureState
{
    u64   sampling_number, context_number;
    u32   type, direction, x, y;
    s32   delta_x, delta_y;
    float velocity_x, velocity_y;
    u32   attributes;
    float scale, rotation_angle;
    s32   point_count;
    struct { u32 x, y; } points[4];
};
enum { HID_NMOUSE_TRANSFER_MEMORY_SIZE = 0xC000, HidNmouseType_JoyLeft = 1 << 1, HidNmouseType_JoyRight = 1 << 2 };
struct Mutex {};
struct Semaphore { std::counting_semaphore<> Count{ 0 }; };
struct Thread { Handle handle; };
typedef void (*ThreadFunc)(void*);
struct MemoryInfo { u64 addr, size; u32 type, attr, perm; };
struct Service {};
enum { ApmPerformanceMode_Normal = 0, AppletId_application = 1, AppletId_systemAppletMenu = 3 };
enum { PdmPlayEventType_Applet = 0, PdmPlayEventType_PowerStateChange = 2 };
enum { PdmAppletEventType_Launch = 0, PdmAppletEventType_Exit = 1, PdmAppletEventType_InFocus = 2, PdmAppletEventType_OutOfFocus = 3 };
struct PdmPlayEvent
{
    struct
    {
        struct { u8 applet_id, event_type; } applet;
        struct { u8 value; } power_state_change;
    } event_data;
    u8 play_event_type;
};

u64    armGetSystemTick();
u64    armGetSystemTickFreq();
u64    armTicksToNs(u64 tick);
u64    armNsToTicks(u64 ns);
void   armDCacheFlush(void* addr, size_t size);
void   svcSleepThread(s64 ns);
Result svcWaitSynchronizationSingle(Handle handle, u64 timeout);
Result svcClearEvent(Handle handle);
void   randomGet(void* buf, size_t len);
Result svcCancelSynchronization(Handle thread);
Result threadCreate(Thread* t, ThreadFunc entry, void* arg, void* stack, size_t stack_size, int priority, int core);
Result threadStart(Thread* t);
Result threadWaitForExit(Thread* t);
Result threadClose(Thread* t);
inline void mutexInit(Mutex*) {}
inline void mutexLock(Mutex*) {}
inline void mutexUnlock(Mutex*) {}
inline void semaphoreInit(Semaphore*, u64) {} // only used with 0
inline void semaphoreSignal(Semaphore* s) { s->Count.release(); }
inline void semaphoreWait(Semaphore* s) { s->Count.acquire(); }
Result svcSignalEvent(Handle handle);
Result svcCloseHandle(Handle handle);
Result svcCreateSession(Handle* out_server, Handle* out_client, u32 is_light, u64 name);
Result svcQueryMemory(MemoryInfo* out, u32* page, u64 address);
Result svcGetProcessId(u64* out, Handle process);
Result svcGetInfo(u64* out, u32 id, Handle handle, u64 sub_id);
Result svcSetThreadCoreMask(Handle thread, s32 core, u32 mask);
Result svcSetThreadPriority(Handle thread, u32 priority);
Result svcGetThreadPriority(s32* out, Handle thread);
extern "C" u64 heapGetFreeSize();
extern "C" Result svcSetHeapSize(void** out, u64 size);
extern "C" [[noreturn]] void diagAbortWithResult(Result result);
void   serviceCreate(Service* s, Handle handle);
void   serviceClose(Service* s);
Result smGetService(Service* out, const char* name);
enum { SfBufferAttr_In = 1, SfBufferAttr_Out = 2, SfBufferAttr_HipcMapAlias = 4, SfBufferAttr_HipcAutoSelect = 32 };
struct ServiceDispatchParams { u32 buffer_attrs[8]; struct { const void* ptr; size_t size; } buffers[8]; bool in_send_pid; u32 in_num_handles; Handle in_handles[8]; };
#define serviceDispatchOut(s, id, out, ...) fakeServiceDispatchOut(s, id, &(out) __VA_OPT__(, ServiceDispatchParams{ __VA_ARGS__ }))
Result fakeServiceDispatchOut(Service* s, u32 id, u32* out);
Result fakeServiceDispatchOut(Service* s, u32 id, void* out);
Result fakeServiceDispatchOut(Service* s, u32 id, void* out, ServiceDispatchParams params);
Result serviceDispatchImpl(Service* s, u32 id, const void* in, size_t in_size, void* out, size_t out_size, ServiceDispatchParams params);
#define serviceDispatch(s, id, ...)               serviceDispatchImpl(s, id, nullptr, 0, nullptr, 0, ServiceDispatchParams{ __VA_ARGS__ })
#define serviceDispatchIn(s, id, in, ...)         serviceDispatchImpl(s, id, &(in), sizeof(in), nullptr, 0, ServiceDispatchParams{ __VA_ARGS__ })
#define serviceDispatchInOut(s, id, in, out, ...) serviceDispatchImpl(s, id, &(in), sizeof(in), &(out), sizeof(out), ServiceDispatchParams{ __VA_ARGS__ })
struct TransferMemory { Handle handle; size_t size; u32 perm; void* src_addr; void* map_addr; };
Result tmemCreateFromMemory(TransferMemory* t, void* memory, size_t size, u32 perm);
Result tmemCreate(TransferMemory* t, size_t size, u32 perm);
void   tmemLoadRemote(TransferMemory* t, Handle handle, size_t size, u32 perm);
Result tmemMap(TransferMemory* t);
Result tmemUnmap(TransferMemory* t);
Result tmemClose(TransferMemory* t);
Result tmemCloseHandle(TransferMemory* t);
Result fsInitialize();
void   fsExit();
Result fsdevMountSdmc();
Result fsdevGetLastResult();
Result fsdevCommitDevice(const char* name);
Result fsdevUnmountAll();
#define FS_MAX_PATH 0x301
struct FsFileSystem { Service s; void* Fake; };
struct FsDir { void* handle; };
struct FsDirectoryEntry { char name[FS_MAX_PATH]; s8 type; s64 file_size; };
enum FsDirEntryType { FsDirEntryType_Dir = 0, FsDirEntryType_File = 1 };
enum { FsDirOpenMode_ReadDirs = 1 << 0, FsDirOpenMode_ReadFiles = 1 << 1 };
int    fsdevTranslatePath(const char* path, FsFileSystem** device, char* outpath);
Result fsFsOpenDirectory(FsFileSystem* fs, const char* path, u32 mode, FsDir* out);
Result fsDirRead(FsDir* d, s64* total_entries, size_t max_entries, FsDirectoryEntry* buf);
void   fsDirClose(FsDir* d);
struct FsFile { void* Fake; };
enum { FsOpenMode_Read = 1 << 0, FsOpenMode_Write = 1 << 1 };
enum { FsReadOption_None = 0, FsWriteOption_None = 0 };
FsFileSystem* fsdevGetDeviceFileSystem(const char* name);
Result fsFsCreateFile(FsFileSystem* fs, const char* path, s64 size, u32 option);
Result fsFsDeleteFile(FsFileSystem* fs, const char* path);
Result fsFsCreateDirectory(FsFileSystem* fs, const char* path);
Result fsFsDeleteDirectoryRecursively(FsFileSystem* fs, const char* path);
Result fsFsCleanDirectoryRecursively(FsFileSystem* fs, const char* path);
Result fsFsRenameDirectory(FsFileSystem* fs, const char* from, const char* to);
Result fsFsOpenFile(FsFileSystem* fs, const char* path, u32 mode, FsFile* out);
Result fsFsCommit(FsFileSystem* fs);
void   fsFsClose(FsFileSystem* fs);
Result fsFileRead(FsFile* f, s64 offset, void* out, u64 size, u32 option, u64* out_read);
Result fsFileWrite(FsFile* f, s64 offset, const void* data, u64 size, u32 option);
Result fsFileFlush(FsFile* f);
void   fsFileClose(FsFile* f);

struct AccountUid { u64 uid[2]; };
struct AccountProfile {};
struct AccountProfileBase { AccountUid uid; u64 lastEditTimestamp; char nickname[0x20]; };
struct AccountUserData;
enum AccountServiceType { AccountServiceType_System = 1 };
inline bool accountUidIsValid(const AccountUid* uid) { return uid->uid[0] != 0 || uid->uid[1] != 0; }
Result accountInitialize(AccountServiceType type);
void   accountExit();
Result accountGetProfile(AccountProfile* out, AccountUid uid);
Result accountProfileGet(AccountProfile* profile, AccountUserData* data, AccountProfileBase* base);
void   accountProfileClose(AccountProfile* profile);

enum FsSaveDataSpaceId { FsSaveDataSpaceId_User = 1 };
enum { FsSaveDataType_Account = 1, FsSaveDataType_Bcat = 2, FsSaveDataType_Device = 3, FsSaveDataType_Cache = 5 };
enum { FsSaveDataRank_Primary = 0 };
struct FsSaveDataAttribute { u64 application_id; AccountUid uid; u64 system_save_data_id; u8 save_data_type, save_data_rank; u16 save_data_index; };
struct FsSaveDataExtraData { FsSaveDataAttribute attr; s64 data_size, journal_size; };
struct FsSaveDataInfo { u64 save_data_id; u8 save_data_space_id, save_data_type; AccountUid uid; u64 application_id; u16 save_data_index; u8 save_data_rank; };
struct FsSaveDataInfoReader { size_t Next; };
Result fsOpenSaveDataInfoReader(FsSaveDataInfoReader* out, FsSaveDataSpaceId space);
Result fsSaveDataInfoReaderRead(FsSaveDataInfoReader* reader, FsSaveDataInfo* out, size_t max_entries, s64* out_count);
void   fsSaveDataInfoReaderClose(FsSaveDataInfoReader* reader);
Result fsOpenSaveDataFileSystem(FsFileSystem* out, FsSaveDataSpaceId space, const FsSaveDataAttribute* attribute);
Result fsOpenReadOnlySaveDataFileSystem(FsFileSystem* out, FsSaveDataSpaceId space, const FsSaveDataAttribute* attribute);
Result fsReadSaveDataFileSystemExtraDataBySaveDataSpaceId(void* out, size_t size, FsSaveDataSpaceId space, u64 id);
Result fsExtendSaveDataFileSystem(FsSaveDataSpaceId space, u64 id, s64 data_size, s64 journal_size);

enum TimeType { TimeType_UserSystemClock };
struct TimeCalendarTime { u16 year; u8 month, day, hour, minute, second, pad; };
struct TimeCalendarAdditionalInfo { u32 wday, yday; };
Result timeInitialize();
void   timeExit();
Result timeGetCurrentTime(TimeType type, u64* out);
Result timeToCalendarTimeWithMyRule(u64 time, TimeCalendarTime* out, TimeCalendarAdditionalInfo* info);

enum PlServiceType { PlServiceType_User = 0 };
enum PlSharedFontType
{
    PlSharedFontType_Standard, PlSharedFontType_ChineseSimplified, PlSharedFontType_ExtChineseSimplified,
    PlSharedFontType_ChineseTraditional, PlSharedFontType_KO, PlSharedFontType_NintendoExt,
};
struct PlFontData { u32 type, offset, size; void* address; };
Result   plInitialize(PlServiceType service_type);
Service* plGetServiceSession();
Result   plGetSharedFontByType(PlFontData* font, PlSharedFontType type);
Service* hidsysGetServiceSession();
u64    appletGetAppletResourceUserId();
enum BsdServiceType { BsdServiceType_Auto };
struct SocketInitConfig { u32 tcp_tx_buf_size, tcp_rx_buf_size, tcp_tx_buf_max_size, tcp_rx_buf_max_size, sb_efficiency, num_bsd_sessions; BsdServiceType bsd_service_type; };
Result socketInitialize(const SocketInitConfig* config);
void   socketExit();
Result sslInitialize(u32 num_sessions);
void   sslExit();
void   sha256CalculateHash(void* dst, const void* src, size_t size);
typedef enum { ColorSetId_Light = 0, ColorSetId_Dark = 1 } ColorSetId;
Result setsysInitialize();
void setsysExit();
Result setsysGetColorSetId(ColorSetId* out);
Result pmdmntInitialize();
void   pmdmntExit();
Result pmdmntGetApplicationProcessId(u64* out);
Result pmdmntGetProcessId(u64* out, u64 program_id);
Result pmdmntGetProgramId(u64* out, u64 pid);
Result pdmqryInitialize();
void   pdmqryExit();
Result pdmqryGetAvailablePlayEventRange(s32* total, s32* first, s32* last);
Result pdmqryQueryPlayEvent(s32 start, PdmPlayEvent* events, s32 count, s32* out_count);

enum TsDeviceCode : u32 { TsDeviceCode_LocationInternal = 0x41000001, TsDeviceCode_LocationExternal = 0x41000002 };
struct TsSession {};
Result tsInitialize();
Result tsOpenSession(TsSession* s, u32 device_code);
Result tsSessionGetTemperature(TsSession* s, float* temperature);
void   tsSessionClose(TsSession* s);
enum PsmChargerType { PsmChargerType_Unconnected = 0, PsmChargerType_EnoughPower = 1 };
struct PsmBatteryChargeInfoFields { u32 temperature_celcius; };
Result psmInitialize();
Result psmGetBatteryChargePercentage(u32* out);
Result psmGetChargerType(PsmChargerType* out);
Result psmGetBatteryChargeInfoFields(PsmBatteryChargeInfoFields* out);

struct TipcService { Handle session; };
enum SfOutHandleAttr { SfOutHandleAttr_HipcCopy = 1, SfOutHandleAttr_HipcMove = 2 };
struct TipcBuffer { const void* ptr; size_t size; };
struct TipcDispatchParams
{
    u32             buffer_attrs[8];
    TipcBuffer      buffers[8];
    u32             in_num_handles;
    Handle          in_handles[8];
    u32             out_num_objects;
    TipcService*    out_objects;
    SfOutHandleAttr out_handle_attrs[8];
    Handle*         out_handles;
};
Result tipcDispatchImpl(TipcService* s, u32 id, const void* in, size_t in_size, void* out, size_t out_size, TipcDispatchParams params);
#define tipcDispatch(s, id, ...)               tipcDispatchImpl(s, id, nullptr, 0, nullptr, 0, TipcDispatchParams{ __VA_ARGS__ })
#define tipcDispatchIn(s, id, in, ...)         tipcDispatchImpl(s, id, &(in), sizeof(in), nullptr, 0, TipcDispatchParams{ __VA_ARGS__ })
#define tipcDispatchOut(s, id, out, ...)       tipcDispatchImpl(s, id, nullptr, 0, &(out), sizeof(out), TipcDispatchParams{ __VA_ARGS__ })
#define tipcDispatchInOut(s, id, in, out, ...) tipcDispatchImpl(s, id, &(in), sizeof(in), &(out), sizeof(out), TipcDispatchParams{ __VA_ARGS__ })
void   tipcCreate(TipcService* s, Handle handle);
void   tipcClose(TipcService* s);
u64    smEncodeName(const char* name);
Result smGetServiceOriginal(Handle* out, u64 name);

struct NacpLanguageEntry { char name[0x200]; char author[0x100]; };
struct NacpStruct
{
    union
    {
        NacpLanguageEntry lang[16];
        struct { u16 buffer_size; u8 buffer[0x2FFE]; } compressed_data;
    } lang_data;
    u8 titles_data_format;
};
struct NsApplicationControlData { NacpStruct nacp; u8 icon[0x20000]; };
enum NsApplicationControlSource { NsApplicationControlSource_Storage = 1 };
Result nsInitialize();
void   nsExit();
Result nsGetApplicationControlData2(NsApplicationControlSource source, u64 application_id, NsApplicationControlData* buffer, size_t size, u8 flag1, u8 acd_idx, u64* actual_size, u32* unk);
Result nacpGetLanguageEntry(NacpStruct* nacp, NacpLanguageEntry** langentry);
