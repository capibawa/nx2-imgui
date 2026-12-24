#pragma once
#include "nx2-imgui/overlay.h"

// opening the sd card while the console starts can hang kaihen up to 20261201.1
static constexpr u64 LogSafeNs = 30000000000;

void Log_SetName(const char* name);
// puts the name into the format. false if the sd card can't be opened
bool Log_GetPath(char* out, size_t size, const char* format);
void Log_Exit();
