#pragma once
#include <switch.h>

Result pluginRuntimeInitialize(Handle* out_ready_event);
Result pluginRuntimeInitializeWithService(Handle* out_ready_event, Handle* out_control_session);
void   pluginRuntimeExit();
int    pluginRunWithStack(int (*entry)(void* context), void* context, size_t stack_size);
