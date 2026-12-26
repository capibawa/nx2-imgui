// an ftp server for the sd card. it runs in threads of its own
#pragma once
#include <string>
#include <switch.h>
#include <vector>

// ftp programs use one to browse, and one for each file they copy at once
static constexpr int MaxServerClients = 12;

struct ServerSettings
{
    int         Port = 5000;
    bool        NeedsLogin = true;
    std::string User, Password;
    bool        IsReadOnly = false;
    std::string Folder = "/";  // clients can't leave it
    int         IdleMinutes = 5; // then a client is disconnected. 0 for never

    bool operator==(const ServerSettings&) const = default;
};

enum ServerState
{
    ServerState_Off,
    ServerState_Starting, // also while it tries again after an error
    ServerState_On,
};

enum ServerError
{
    ServerError_None,
    ServerError_SdCard,   // Code is a Result
    ServerError_Network,  // Code is a Result, or an errno
    ServerError_Port,     // something else uses it. Code is an errno
    ServerError_NoFolder, // it's gone. Code is a Result
};

struct ServerClient
{
    u32         Id;
    std::string Address;
    std::string File;     // that moves now, or empty
    bool        IsUpload; // to the console
    u64         Moved, Size; // Size is 0 if it isn't known
    u64         Speed;    // bytes per second
};

struct ServerStatus
{
    ServerState               State;
    ServerError               Error;
    u32                       Code;
    std::string               Address; // of the console, empty without a network
    std::vector<ServerClient> Clients;
};

// call it once. the server is off until Server_Set
Result       Server_Start();
// it never waits. clients stay connected, unless it's turned off or the port, the login or the folder change
void         Server_Set(const ServerSettings& settings, bool is_on);
// turns it off, and waits until all files are closed
void         Server_Stop();
ServerStatus Server_GetStatus();
void         Server_Disconnect(u32 id);
