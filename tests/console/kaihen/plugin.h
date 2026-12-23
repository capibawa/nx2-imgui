#pragma once
#include <switch.h>

Result pluginRuntimeInitialize(Handle* out_ready_event);
Result pluginRuntimeInitializeWithService(Handle* out_ready_event, Handle* out_control_session);
void   pluginRuntimeExit();
