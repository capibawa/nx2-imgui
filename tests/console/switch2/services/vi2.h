#pragma once
#include <switch.h>

struct Vi2PresentOptions { u8 data[0x40]; };
struct Vi2Dependency { u8 data[16]; };
void vi2MakeBasicPresentOptions(Vi2PresentOptions* out, u32 width, u32 height, u64 system_tick);
