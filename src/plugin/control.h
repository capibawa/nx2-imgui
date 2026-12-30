// what hen asks a plugin that was started with pluginRuntimeInitializeWithService
#pragma once
#include "session.h"

// control is the session from hen. other programs can only open a session with this one if there is an on_first_message. it
// gets the session and the first message of each, on the thread that answers hen, so it must not wait for anything. it has to
// answer the message at some point, and close the session and what is attached
Result Control_Start(Handle control, void (*on_first_message)(Handle session, const Message& message));
// after this nobody answers hen, so end the program soon
void   Control_Stop();
// it should stop, also to be restarted. hen waits 5 seconds for that
bool   Control_IsExitRequested();
// in ms. 0 if hen didn't say that yet
u64    Control_GetLastGameChange();
