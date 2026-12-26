// services of the console, in a game
#pragma once
#include <switch.h>

// the game's sdk has the only connection to the service manager that a process can have, so this goes through it.
// if it fails, it logs why. close it with serviceClose
Result Service_Open(Service* out, const char* name);
// ldr:ro, which is kaihen's, for the functions in kaihen.h
Result Service_OpenRo(Service* out);
