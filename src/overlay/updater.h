// looks for a newer release on github, and puts its files on the sd card. it works in a thread, so nothing here waits
#pragma once
#include <string>
#include <switch.h>

enum UpdateState
{
    UpdateState_Unknown,     // it didn't look yet
    UpdateState_Checking,
    UpdateState_Newest,      // this is the newest version
    UpdateState_Available,
    UpdateState_Downloading,
    UpdateState_Installing,
    UpdateState_Installed,   // but the old version still runs
    UpdateState_Restarting,
};

struct Updater
{
    UpdateState State;
    std::string Version;    // of the newest release
    std::string Summary;    // what's new, for people
    size_t      Size, Received; // of the download
    std::string Error;      // why the last step failed, the state is the one from before it
    UpdateState LastStep;   // that started
};

// call it each time the menu is opened. looks for a new version if that's wanted, and the last time is a day ago
void           Updater_Open(bool checks_daily);
// call it for each picture
const Updater& Updater_Update();
void           Updater_Check();
void           Updater_Install();
void           Updater_Cancel(); // the download
// restarts our plugins that run, and then this one
void           Updater_Restart();
// before the plugin stops. waits for the thread, but not for the network
void           Updater_Exit();
