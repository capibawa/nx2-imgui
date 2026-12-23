#pragma once
#include <switch.h>

Result pluginRuntimeInitialize(Handle* out_ready_event);
void   pluginRuntimeExit();
