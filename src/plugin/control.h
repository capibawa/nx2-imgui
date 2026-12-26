// what hen asks a plugin that was started with pluginRuntimeInitializeWithService
#pragma once
#include <switch.h>

// control is the session from hen. create_session gives other programs a session with this one, and can be null
Result Control_Start(Handle control, Result (*create_session)(Handle* out_client));
// after this nobody answers hen, so end the program soon
void   Control_Stop();
// it should stop, also to be restarted. hen waits 5 seconds for that
bool   Control_IsExitRequested();
