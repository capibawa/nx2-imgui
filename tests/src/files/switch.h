// only what is needed here, from the real libounce
#pragma once
#define LIBNX_HOST_TEST_TLS
#include <switch/types.h>
#include <switch/result.h>
#include <switch/arm/tls.h>
#include <switch/kernel/svc.h>
#include <switch/sf/service.h>

// the headers with these need newlib
#define FS_MAX_PATH 0x301
enum { FsOpenMode_Read = 1, FsOpenMode_Write = 2, FsOpenMode_Append = 4, FsWriteOption_Flush = 1 };
u64 armGetSystemTick();
u64 armTicksToNs(u64 tick);
struct HidAnalogStickState { s32 x, y; };
