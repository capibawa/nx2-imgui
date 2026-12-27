# Plugins

Starts and stops kaiHEN plugins without restarting the console.

![Running plugins and their At boot switches](../../docs/plugins-menu.png)

[Stopping, starting and restarting a plugin](../../docs/plugins.webp) (earlier menu)

To install it and open the menu, see [Installing](../../README.md#installing).

- **Stop:** the plugin stays off until you start it, or until kaiHEN or the console restarts.
- **Restart:** also loads a new version of the `.nso` from the SD card.
- **At boot:** whether the plugin starts with kaiHEN. Turning it off creates `flags/manual.flag` in the plugin's folder.

All plugins share the same memory. If there isn't enough left to start one or to open its menu, stop another.

If a plugin doesn't start, the list says why. Its log is in `/logs`.

`nx2-imgui` and this plugin aren't in the list, because you need both to start plugins again.
