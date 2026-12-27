#pragma once
#include <stddef.h>
#include <switch.h>

// unpacks raw deflate data, rfc 1951. returns the size, or 0 if it's broken or doesn't fit
size_t Inflate(const u8* data, size_t size, u8* out, size_t capacity);
