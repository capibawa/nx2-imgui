#pragma once
#include <switch.h>

struct Vi2PresentOptions { u16 crop[4]; u64 flags; u8 data[0x30]; };
struct Vi2Dependency { u8 data[16]; };
void vi2MakeBasicPresentOptions(Vi2PresentOptions* out, u32 width, u32 height, u64 system_tick);
