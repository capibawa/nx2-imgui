#pragma once
#include <string>
#include <string_view>

enum { Layout_Panel, Layout_Bar, Layout_Compact };
enum { Lows_Off, Lows_OnePercent, Lows_MinMax };
enum { CpuLoad_Off, CpuLoad_EachCore, CpuLoad_Overall };
enum { Temperature_Off, Temperature_Chip, Temperature_All };

struct Settings
{
    int Shown       = 1;
    int Layout      = Layout_Panel;
    int Lows        = Lows_OnePercent;
    int Graph       = 1;
    int CpuLoad     = CpuLoad_EachCore;
    int GpuLoad     = 1;
    int Temperature = Temperature_Chip;
    int Battery     = 1;
    int Corner      = 0;  // top left, top right, bottom left, bottom right
    int TextSize    = 1;  // small, medium, large
    int Background  = 70; // percent

    bool operator==(const Settings&) const = default;
};

// returns the name of the first wrong setting, or an empty one
std::string_view Settings_Parse(const char* text, Settings& settings);
std::string Settings_Format(const Settings& settings);
