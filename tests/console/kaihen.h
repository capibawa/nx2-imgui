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
