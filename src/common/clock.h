#pragma once
#include <switch.h>

inline u64 NowNs() { return armTicksToNs(armGetSystemTick()); }
inline u64 NowMs() { return NowNs() / 1000000; }
