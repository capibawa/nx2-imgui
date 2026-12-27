// one client: its commands, and the files and lists it asks for
#pragma once
#include "server.h"
#include <atomic>

// changes while sessions run
struct SharedState
{
    std::atomic<bool> IsReadOnly;
    std::atomic<int>  IdleMinutes;
    std::atomic<int>  ClientCount;
    std::atomic<int>  MaxSocketBuffer; // that the console gives a socket
};

struct Connection
{
    int               Socket;
    u32               Address; // of the client, like in sockaddr_in
    std::atomic<bool> IsEnded; // set to end it
    Mutex             Lock;
    ServerClient      Shown;   // needs the lock
};

// until the client leaves or the connection is ended. what can change of the settings comes from the shared state
void Session_Run(Connection& connection, const ServerSettings& settings, const SharedState& shared);
