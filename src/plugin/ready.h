#pragma once

// for what can't wait for OnStart. a plugin can define it. it runs once kaihen knows that the plugin has started, and must not
// use the sd card (or the log) with versions of kaihen up to 20261201.1, see LogSafeNs
void Plugin_OnReady();
