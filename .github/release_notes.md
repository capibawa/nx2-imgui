There's a new plugin that runs an FTP server on the console, and you can now type text in plugins.

**Replace `nx2-imgui.nso` and all plugins.** The cheat helper in your games can stay as it is. If you skipped 0.5.0, also read [its notes](https://github.com/capibawa/nx2-imgui/releases/tag/v0.5.0).

## What's new

- **FTP:** copy files to and from the SD card over your network, also while you play. The server is off until you turn it on, and asks for a login. You can choose the port and folder, make it read-only, or let it start with the console. [Here's how it works](https://github.com/capibawa/nx2-imgui/blob/v0.6.0/plugins/ftp/README.md).
- **Keyboard:** text fields in plugins open a keyboard on the screen. You can use it by touch or with a controller.
- **Mods:** the menu now always opens at the running game, also if you close it and open it again right away. The list of games starts at the one you had highlighted last.
- **Plugin manager:** it no longer misses new plugins if you close the menu and open it again right away.
- **Cheats:** the number pad opens in its right size.
- **FPS:** the background slider keeps moving while you hold A.
- **Checkboxes:** checked ones stay blue while they are highlighted.

## Download

Extract the zip and copy its folders to the SD card. You can leave out what you don't need.

| File | What it is | Folder |
|---|---|---|
| `nx2-imgui.nso` | The overlay, which all plugins need | `/kaihen/plugins` |
| `nx2-imgui-fps.nso` | Plugin that shows the frame rate, load, temperatures and battery | `/kaihen/plugins` |
| `nx2-imgui-cheats.nso` | Plugin that finds, changes and freezes values in games | `/kaihen/plugins` |
| `nx2-imgui-mods.nso` | Plugin that turns game mods on and off | `/kaihen/plugins` |
| `nx2-imgui-ftp.nso` | Plugin that runs an FTP server for the SD card | `/kaihen/plugins` |
| `nx2-imgui-plugins.nso` | Plugin that starts and stops other plugins | `/kaihen/plugins` |
| `nx2-imgui-demo.nso` | Plugin with the ImGui demo | `/kaihen/plugins` |
| `nx2-imgui-demo.nro` | App with the ImGui demo | `/switch` |

- Ultrahand only conflicts with our overlay, `nx2-imgui.nso`. If you use the overlay and its plugins, remove Ultrahand first. You can keep it if you only want the app.
- Restart kaiHEN after copying the files.
- You need kaiHEN from December 19, 2026 or later. Its last release, 20261201.1, is older, so [build it from source](https://github.com/ouncebrew/kaihen).
- The FPS and cheat plugins only work in Switch 2 games.
- FTP doesn't encrypt passwords or files, so only use it in a network you trust.
- Don't use KaiMods and the mods plugin for the same game. KaiMods can delete your mods' files.
- Before you delete the cheat plugin, close the game and press "Remove from all games" in its menu.

## For developers

- **ImGui inside of games:** a LayeredFS mod can now show ImGui windows, for example to debug it. They are drawn on the GPU with the game's NVN device. This is experimental and was only tested in Mario Kart World. [Here's how to use it](https://github.com/capibawa/nx2-imgui/blob/v0.6.0/docs/game-mods.md).
- **New folders:** `overlay/` is gone. To update your plugin, copy `include/`, `src/common/` and `src/plugin/` instead, and put only `include/` and Dear ImGui on the include path. Plugins in this repository go into `examples/plugin/` instead of `examples/overlay/`.
- **New includes:** use `nx2-imgui/overlay.h` instead of `overlay.h`, the same for `theme.h` and `game.h`, and compile everything with `-DIMGUI_USER_CONFIG='"nx2-imgui/imgui_config.h"'`.
- **Text fields:** `ImGui::InputText` opens the keyboard by itself. It only has ASCII characters, and doesn't open for `InputTextMultiline`. ImGui also turns a slider into a text field while A is held, and `ImGuiSliderFlags_NoInput` prevents that.
- **`theme.h`:** `BeginList` now sets the item spacing to 0, so lists with spacing of their own look different. For checkboxes that stay blue, use `ThemeCheckbox`.
- **`OpenMenu`** in `OverlayInfo` is called each time your menu is opened, right before it's drawn.

More is in [ImGui in a plugin](https://github.com/capibawa/nx2-imgui/blob/v0.6.0/docs/plugins.md).
