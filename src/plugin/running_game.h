#pragma once
#include <switch.h>

static constexpr u64 UnknownGame = ~0ul; // something runs

// of all programs in a game
static constexpr u64 GetGameId(u64 program_id) { return program_id & ~0xFFFul; }

// its id, 0 or UnknownGame. only for one thread
u64 FindRunningGame(u64* out_pid = nullptr);
