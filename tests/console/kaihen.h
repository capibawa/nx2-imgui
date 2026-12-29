#pragma once
#include <switch.h>

Result kaihenOpenProcessMemoryService(Service* out);
Result kaihenGetApplicationProcess(Service* ro, u64 pid, Handle* out);
Result kaihenQueryApplicationMemory(Service* ro, Handle process, u64 address, MemoryInfo* out);
Result kaihenReadApplicationMemory(Service* ro, Handle process, u64 address, void* out, size_t size);
Result kaihenWriteApplicationMemory(Service* ro, Handle process, u64 address, const void* data, size_t size);

struct HenPluginName { char name[64]; };
Result kaihenAttachProcess(Service* ro);
#define KAIHEN_CODE_WRITE_MAX_RANGES 64
enum { KaihenCodeWriteFlag_CheckExpected = 1 };
struct KaihenCodeWrite { u64 address; u32 size, flags; };
Result kaihenWriteCode(Service* ro, const KaihenCodeWrite* writes, size_t count, const void* payload, size_t payload_size, u32* out_written);
Result kaihenOpenHomebrewSession(Service* ro, Service* out);
Result henOpenPlugin(Service* hen, const HenPluginName* name, Service* out);

struct HenGameModuleFolder { char path[64]; };
Result henAddGameModules(Service* hen, const HenGameModuleFolder* folder);

Result henGetFilesystemRoot(Service* hen, Handle* out);

enum HenLayeredFsPhase { HenLayeredFsPhase_Ready = 10, HenLayeredFsPhase_Failed, HenLayeredFsPhase_Unsafe, HenLayeredFsPhase_Disabled };
struct HenLayeredFsStatus { HenLayeredFsPhase phase; Result result; };
Result henGetLayeredFsStatus(Service* hen, HenLayeredFsStatus* out);
struct HenApplicationLaunchStatus { u64 program_id; Result overlay_result; u32 overlay_files, overlay_published, overlay_route; };
Result henGetApplicationLaunchStatus(Service* hen, HenApplicationLaunchStatus* out);
