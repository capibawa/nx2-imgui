// gets a file from a web server, with nothing but libounce: its sockets, and the console's ssl service for https
#pragma once
#include <switch.h>
#include <atomic>
#include <string>

struct HttpDownload
{
    static constexpr size_t MaxSize = 16 * 1024 * 1024;

    std::string Url;   // changes if the server sends us somewhere else
    std::string Type;  // what the server calls it, like image/png. can be empty
    std::string Body;
    std::string Error; // for people, if it didn't work and wasn't cancelled

    // other threads can only use these until it's over
    std::atomic<bool>   IsCancelled{false};
    std::atomic<size_t> Received{0}, Size{0}; // of the body. the size is 0 if the server doesn't tell
    std::atomic<u32>    Lookup{0};            // for Http_Cancel, which ends the search for the server with it
};

// returns when it's over, true if it worked. needs socketInitialize and sslInitialize
bool Http_Get(HttpDownload* download);

// from another thread. Http_Get returns within about 0.1 seconds
void Http_Cancel(HttpDownload* download);
