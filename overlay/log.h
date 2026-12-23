#pragma once
#include "overlay.h"

// opening the sd card while the console starts can hang kaihen up to 20261201.1
static constexpr u64 LogSafeNs = 30000000000;

void Log_SetName(const char* name);
void Log_Exit();
