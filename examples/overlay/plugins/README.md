# Plugins

Starts and stops kaiHEN plugins without restarting the console.

![Stopping, starting and restarting a plugin](../../../docs/plugins.webp)

To install it and open the menu, see [Running a plugin](../../../README.md#running-a-plugin).

- **Stop:** the plugin stays off until you start it, or until kaiHEN or the console restarts.
- **Restart:** also loads a new version from the SD card.
- **At boot:** if the plugin starts with the console.

All plugins share the free memory. If there isn't enough to start one, stop another.

If a plugin doesn't start, look at `/logs` and `/kaihen/plugin-status.txt`.

`nx2-imgui` and this plugin aren't in the list, because you need both to start plugins again.
