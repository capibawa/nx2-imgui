// the game's threads can have a small stack. returns once function did.
// also keeps x18, which newlib changes and games may use
#pragma once

extern "C" void Stack_Call(void (*function)(), void* stack_end);
