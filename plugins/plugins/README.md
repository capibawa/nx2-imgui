# Plugins

Starts and stops kaiHEN plugins without restarting the console.

![Stopping, starting and restarting a plugin](../../docs/plugins.webp)

To install it and open the menu, see [Installing](../../README.md#installing).

- **Stop:** the plugin stays off until you start it, or until kaiHEN or the console restarts.
- **End now:** for a plugin that doesn't stop by itself. What it was saving or copying can get lost.
- **Restart:** also loads a new version of the `.nso` from the SD card.
- **At boot:** whether the plugin starts with kaiHEN. Turning it off creates `flags/manual.flag` in the plugin's folder.

All plugins share the same memory. The menu shows how much is left at the top. If there isn't enough to start a plugin or to open its menu, stop another.

If a plugin doesn't start, the list says why. Its log is in `/logs`, and what kaiHEN says about it in `/kaihen/plugin-status.txt`.

`nx2-imgui` and this plugin aren't in the list, because you need both to start plugins again. The list has space for 48 plugins with these two.

After copying a plugin to `/kaihen/plugins`, open the menu again to see it.
