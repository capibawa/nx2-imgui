This release has a new main menu that can look for updates, and the Joy-Con 2 works as a mouse in all menus. The FTP server is faster when you copy many small files, and the cheats menu has button shortcuts.

**Replace all files in `kaihen/plugins` this time.** The new plugins don't work with an older `nx2-imgui.nso`. The cheat helper in your games can stay as it is. If you use the ImGui Demo mod, replace that too. If you have a version before 0.9.0, read [the 0.9.0 notes](https://github.com/capibawa/nx2-imgui/releases/tag/v0.9.0) too.

## What's new

- **Main menu:** it shows the names of the plugins and what they do right now, like how many cheats are on.
- **Updates:** choose the version at the bottom of the menu to look for a new release and install it. You can also turn on automatic checks there.
- **Mouse:** put a Joy-Con 2 on a table and move it to get a pointer. Click with ZL or ZR, and scroll with the stick.
- **FTP:** the server is rewritten. Copying many small files and opening large folders is faster.
- **Cheats:** the main buttons in the menu have shortcuts. An icon shows which button to press, like X for "Enter the number".

## Download

Extract the zip, copy `kaihen` and `switch` to the SD card and restart kaiHEN. The [README](https://github.com/capibawa/nx2-imgui/blob/v0.10.0/README.md#installing) says what each file does, so you can leave out what you don't need.

- You need kaiHEN from December 19, 2026 or later. Its last release, 20261201.1, is older, so [build it from source](https://github.com/ouncebrew/kaihen).
- Remove Ultrahand first, unless you only want the app or game mods.

## For developers

- **New names:** in `OverlayInfo`, `DrawMenu`, `DrawHud` and `OpenMenu` are now `OnDrawMenu`, `OnDrawHud` and `OnOpenMenu`. Change them when you update your project. Plugins that are already built still work.
- **`OnStop`:** a plugin can clean up right before it stops or restarts.
- **Name in the menu:** set `Title` for the name of your plugin, and `OnDescribe` for a few words next to it, like "On".
- **Touch in game mods:** your menu works with the touch screen. The game gets no touches while it's open.
- **HDR in game mods:** colors look the same as in games without HDR.
- **Menu buttons in game mods:** set `MenuButtons` in `OverlayInfo` to open the menu with other buttons than both sticks.
- **Apps:** the docs explain [what to clean up when an app closes](https://github.com/capibawa/nx2-imgui/blob/v0.10.0/docs/apps.md#closing).

To update your own project, copy `include/`, `src/common/`, and `src/plugin/` or `src/mod/` again. Mods also need the `imgui_impl_nvn` files from `backends/`.
