// the code and data of the running game, only for plugins. kaihen can't reach its heap
#pragma once
#include <functional>
#include <switch.h>
#include <vector>

// a part of the game that was loaded from a file. most games have rtld, main and sdk, in this order, and maybe subsdks
// between the last two
struct GameModule
{
    u64                     Start, CodeEnd, End; // the data that changes is at the end
    std::vector<MemoryInfo> Constants;
};

struct Game
{
    Service Memory;
    Handle  Process;
    bool    Connected = false;

    // connects to kaihen if needed. close it right away again, closing the game while it's open can freeze the console
    Result Open(u64 pid);
    void   Close();
    // kaihen only has four connections, but a new one takes as long as a read
    void   Disconnect();
    bool   Read(u64 address, void* out, size_t size);
    bool   Write(u64 address, const void* data, size_t size);
    // each region outside of the heap, until use returns false
    void   Walk(const std::function<bool(const MemoryInfo&)>& use);
    // looks at the start of the data of each module. 0 if it's not there
    u64    Find(u64 magic);
    std::vector<GameModule> FindModules();
    // changes with each version of the game. without zeros at the end, and empty if it wasn't found
    std::vector<u8> ReadBuildId(const GameModule& module);
};
