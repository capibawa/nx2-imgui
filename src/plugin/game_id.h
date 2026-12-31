#pragma once
#include <stdio.h>
#include <string>
#include <switch.h>

// of all programs in a game
static constexpr u64 GetGameId(u64 program_id) { return program_id & ~0xFFFul; }

// like the names of its folders on the sd card
inline std::string GetIdText(u64 id)
{
    char text[17];
    snprintf(text, sizeof(text), "%016lx", (unsigned long)id);
    return text;
}
