There's a new plugin that turns your game mods on and off, and all menus work better with a controller.

**Replace `nx2-imgui.nso` and all plugins.** Then open the cheat menu once in each game you use cheats in, so that the cheat helper shows up in the new plugin.

## What's new

- **Mods:** turn a game's mods on and off on the console. You can choose which mod is used if two change the same file, and save sets of mods. [Here's how it works](https://github.com/capibawa/nx2-imgui/blob/v0.5.0/plugins/mods/README.md).
- **Cheats:** the cheat helper is now a mod too, so you can turn it off for a game and back on without adding it again.
- **Controller:** the left stick moves the highlight and the right stick scrolls. The highlight stays in view while you scroll, and no longer gets lost when a menu changes.
- **Touch:** after you've touched the screen, the first press of A or a direction only shows where the highlight is.
- **Menus:** they no longer flash when their size changes.

## Download

Extract the zip and copy its folders to the SD card. You can leave out what you don't need.

| File | What it is | Folder |
|---|---|---|
| `nx2-imgui.nso` | The overlay, which all plugins need | `/kaihen/plugins` |
| `nx2-imgui-fps.nso` | Plugin that shows the frame rate, load, temperatures and battery | `/kaihen/plugins` |
| `nx2-imgui-cheats.nso` | Plugin that finds, changes and freezes values in games | `/kaihen/plugins` |
| `nx2-imgui-mods.nso` | Plugin that turns game mods on and off | `/kaihen/plugins` |
| `nx2-imgui-plugins.nso` | Plugin that starts and stops other plugins | `/kaihen/plugins` |
| `nx2-imgui-demo.nso` | Plugin with the ImGui demo | `/kaihen/plugins` |
| `nx2-imgui-demo.nro` | App with the ImGui demo | `/switch` |

- Remove Ultrahand first, if it's installed. Restart kaiHEN after copying the files.
- You need kaiHEN from December 19, 2026 or later.
- The FPS and cheat plugins only work in Switch 2 games.
- Don't use KaiMods and the mods plugin for the same game. KaiMods can delete your mods' files.
- Before you delete the cheat plugin, close the game and press "Remove from all games" in its menu.

## For developers

- Rebuild your plugin with the new `overlay/` folder to get the better controls. Your code can stay the same.
- Compile it and Dear ImGui with `-DIMGUI_USER_CONFIG='"imgui_config.h"'` instead of `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS`. If you forget it, the compiler tells you.
- Our own plugins have moved from `examples/overlay/` to `plugins/`.

More is in the [README](https://github.com/capibawa/nx2-imgui#readme).
