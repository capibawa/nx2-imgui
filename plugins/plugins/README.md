# Plugin Manager

With this plugin you can start and stop kaiHEN plugins without restarting the console.

![Stopping, starting and restarting a plugin](../../docs/plugins.webp)

To install it and open the menu, see [Installing](../../README.md#installing).

- **Stop:** the plugin stays off until you start it again, or until kaiHEN or the console restarts.
- **End now:** for a plugin that doesn't stop by itself. If it was saving or copying something, that can get lost.
- **Restart:** stops the plugin and starts it again. If there's a new version of its `.nso` on the SD card, it loads that.
- **At boot:** whether the plugin starts with kaiHEN. If you turn it off, the menu creates `/kaihen/plugins/<name>/flags/manual.flag`.

If you copy a new plugin to `/kaihen/plugins`, close the menu and open it again to see it.

All plugins share the same memory, and the menu shows at the top how much is left. If there isn't enough to start a plugin or to open its menu, stop another one.

If a plugin doesn't start, the list says why. You can also look at its log in `/logs`, and at `/kaihen/plugin-status.txt`, where you see what kaiHEN says about it.

`nx2-imgui` and this plugin aren't in the list, because you need both to start plugins again. The list has space for 48 plugins, including these two.
