#pragma once
#include <switch.h>

Result kaihenOpenProcessMemoryService(Service* out);
Result kaihenGetApplicationProcess(Service* ro, u64 pid, Handle* out);
Result kaihenQueryApplicationMemory(Service* ro, Handle process, u64 address, MemoryInfo* out);
Result kaihenReadApplicationMemory(Service* ro, Handle process, u64 address, void* out, size_t size);
