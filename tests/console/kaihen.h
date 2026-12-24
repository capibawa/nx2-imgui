#pragma once
#include <switch.h>

Result kaihenOpenProcessMemoryService(Service* out);
Result kaihenGetApplicationProcess(Service* ro, u64 pid, Handle* out);
Result kaihenQueryApplicationMemory(Service* ro, Handle process, u64 address, MemoryInfo* out);
Result kaihenReadApplicationMemory(Service* ro, Handle process, u64 address, void* out, size_t size);
Result kaihenWriteApplicationMemory(Service* ro, Handle process, u64 address, const void* data, size_t size);

struct HenPluginName { char name[64]; };
Result kaihenAttachProcess(Service* ro);
Result kaihenOpenHomebrewSession(Service* ro, Service* out);
Result henOpenPlugin(Service* hen, const HenPluginName* name, Service* out);

enum HenLayeredFsPhase { HenLayeredFsPhase_Ready = 10, HenLayeredFsPhase_Failed, HenLayeredFsPhase_Unsafe, HenLayeredFsPhase_Disabled };
struct HenLayeredFsStatus { HenLayeredFsPhase phase; Result result; };
Result henGetLayeredFsStatus(Service* hen, HenLayeredFsStatus* out);
struct HenApplicationLaunchStatus { u64 program_id; Result overlay_result; u32 overlay_files, overlay_published, overlay_route; };
Result henGetApplicationLaunchStatus(Service* hen, HenApplicationLaunchStatus* out);
