#pragma once
#include <stddef.h>

struct Settings
{
    int Shown      = 1;
    int Corner     = 0;  // top left, top right, bottom left, bottom right
    int TextSize   = 1;  // small, medium, large
    int Background = 70; // percent
    int FrameTime  = 1;
    int Graph      = 1;
    int CpuLoad    = 1;

    bool operator==(const Settings&) const = default;
};

// what's missing or wrong gets the default
Settings Settings_Parse(const char* text);
void     Settings_Format(const Settings& settings, char* out, size_t size);
