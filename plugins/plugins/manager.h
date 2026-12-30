// the plugins in /kaihen/plugins. hen starts and stops them
#pragma once
#include "hen.h"

static constexpr int MaxListed = 48;

struct ListedPlugin
{
    HenPluginName Name;
    bool          StartsAtBoot;
    bool          IsSelf;
    bool          IsRemoved;      // only its folder is left. it can still run until kaihen restarts
    bool          WasRunning;     // since this plugin first saw it
    bool          IsKnown;        // hen said the state
    HenState      State;
    Result        BootError;      // why it didn't start with the console
};

struct Manager
{
    ListedPlugin  Plugins[MaxListed];
    int           Count;
    bool          CanRead; // the folder
    bool          HasMore; // than fit into the list
    bool          CantSave;
    Result        Error;   // from hen, then the states are not known

    // the last thing it was asked to do
    HenPluginName ActionName;
    HenActionType Action;
    bool          IsBusy;
    Result        ActionError; // until something else happens to the plugin
};

// each time the menu is opened, before the first update
void     Manager_Open();
// call it for each picture. it only looks for changes from time to time, and never waits for hen
Manager& Manager_Update();
void     Manager_Run(const HenPluginName& name, HenActionType action);
void     Manager_SetStartsAtBoot(ListedPlugin& plugin, bool starts);
