# Plugins

Starts and stops kaiHEN plugins, without restarting the console.

To install it and open the menu, see [Running a plugin](../../../README.md#running-a-plugin).

- **Start, Stop, Restart:** a stopped plugin stays off until you start it, or until the console or kaiHEN restarts. "Restart" also loads a new version that you copied to the SD card.
- **At boot:** if it starts with the console. Turn it off for plugins you rarely use, and start them here when you need them.
- **Memory:** all plugins share it. Stop some if there isn't enough left for another one.

If a plugin didn't start, it says why. The logs in `/logs` and `/kaihen/plugin-status.txt` say more.

Cheats that are frozen stay frozen when you stop the cheat plugin, until the game is closed.

It lists all plugins in `/kaihen/plugins`, not only those for nx2-imgui. Only `nx2-imgui` and this plugin are left out, because without them there is no menu to start them again.
