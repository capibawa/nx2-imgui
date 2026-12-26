// the heap starts with 2 MB and grows when malloc needs more, up to __nx_heap_size. what is free at its end goes back
#pragma once
#include <stddef.h>

// if this much is free, or the console still has some for the heap. it can be in several parts
bool Heap_HasRoom(size_t size);
