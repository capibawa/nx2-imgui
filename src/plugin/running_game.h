#pragma once
#include "game_id.h"

static constexpr u64 UnknownGame = ~0ul; // something runs

// its id, 0 or UnknownGame. only for one thread
u64 FindRunningGame(u64* out_pid = nullptr);
