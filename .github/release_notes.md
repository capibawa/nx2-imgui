There's a new plugin for managing your other plugins, and the FPS plugin got a big update.

**Replace `nx2-imgui.nso` and all plugins.** Plugins from 0.3.0 still work, but don't have all of the fixes.

## What's new

- **Plugin manager:** start, stop and restart your plugins without restarting the console. [Here's how it works](https://github.com/capibawa/nx2-imgui/blob/v0.4.0/examples/overlay/plugins/README.md).
- **FPS:** you can now see the GPU load, temperatures, battery and 1% low too, in three layouts. Short stutters stick out in the graph.
- **Colors:** the FPS display no longer looks washed out with a see-through background.
- **New look:** all menus now have the same design.
- **Memory:** the overlay needs 8 MB less and each plugin 2 MB less, so more plugins fit.

## Download

Extract the zip and copy its folders to the SD card. You can leave out what you don't need.

| File | What it is | Folder |
|---|---|---|
| `nx2-imgui.nso` | The overlay, which all plugins need | `/kaihen/plugins` |
| `nx2-imgui-fps.nso` | Plugin that shows the frame rate, load, temperatures and battery | `/kaihen/plugins` |
| `nx2-imgui-cheats.nso` | Plugin that finds, changes and freezes values in games | `/kaihen/plugins` |
| `nx2-imgui-plugins.nso` | Plugin that starts and stops other plugins | `/kaihen/plugins` |
| `nx2-imgui-demo.nso` | Plugin with the ImGui demo | `/kaihen/plugins` |
| `nx2-imgui-demo.nro` | App with the ImGui demo | `/switch` |

- Remove Ultrahand first, if it's installed. Restart kaiHEN after copying the files.
- You need kaiHEN from December 19, 2026 or later.
- The FPS and cheat plugins only work in Switch 2 games.
- Save your game before you search for a number. In rare cases, a search can crash it.
- Before you delete the cheat plugin, close the game and press "Remove from all games" in its menu.

## For developers

- Rebuild your plugin with the new `overlay/` folder to draw its windows on whole pixels. Your code can stay the same.
- A plugin now reserves 6 MB instead of 8 MB. If yours needs more, define `__nx_heap_size`.

More is in the [README](https://github.com/capibawa/nx2-imgui#readme).
