The menus have a new look with a light and a dark theme, holding C can open a plugin directly, and the cheats plugin can save which codes are on.

**If you have 0.10.0, you can update in the menu.** Choose the version at the bottom of it. The cheat helper in your games can stay as it is. If you have an older version, replace all files in `kaihen/plugins` and read [the 0.10.0 notes](https://github.com/capibawa/nx2-imgui/releases/tag/v0.10.0) too.

## What's new

- **New look:** all menus have the same design, and follow the light or dark theme of the console. You can also choose one in the settings.
- **Hold C to open:** choose a plugin in the settings to skip the list. ZL + ZR + - still opens the list.
- **B goes back:** from the first page of our plugins to the list, and from there out of the menu.
- **Updates:** they're in the settings now, and no longer at the bottom of the menu.
- **Cheats:** "Save" remembers the codes that are on, and "Load" turns them on again after you restart the game.
- **Logs:** if a plugin doesn't work, open "Plugin details" and press "View log".
- **Touch:** you can scroll a list with a finger from anywhere in it.

## Download

Extract the zip, copy `kaihen` and `switch` to the SD card and restart kaiHEN. The [README](https://github.com/capibawa/nx2-imgui/blob/v0.11.0/README.md#installing) says what each file does, so you can leave out what you don't need.

- You need kaiHEN from December 19, 2026 or later. Its last release, 20261201.1, is older, so [build it from source](https://github.com/ouncebrew/kaihen).
- Remove Ultrahand first, unless you only want the app or game mods.

## For developers

- **Theme:** your menus can look like ours, see [Theme and controls](https://github.com/capibawa/nx2-imgui/blob/v0.11.0/docs/theme.md). [The names from 0.10.0](https://github.com/capibawa/nx2-imgui/blob/v0.11.0/docs/theme.md#names-from-v0100) still work, but are always dark.
- **`Overlay_CloseMenu` and `Overlay_GoBack`:** close the menu from your code, or go back to the list if it was opened from there. `Theme::IsBackPressed` tells you when B was pressed for that.
- **`OnStart` and `OnCloseMenu`:** load settings and start threads in `OnStart`, and save in `OnCloseMenu`. Game mods only have `OnCloseMenu`.
- **`OnGetDot`:** shows a green, yellow or red dot next to the text from `OnDescribe`.
- **`Version`, `Author` and `Repository`:** set them in `OverlayInfo` to show them under "Plugin details" in the menu.
- **Settings:** `Overlay_SaveSettings` now fails after `Overlay_LoadSettings` returned false, so that nothing in the file is lost.

To update your own project, delete `include/nx2-imgui/`, `src/common/`, and `src/plugin/` or `src/mod/`, and copy them again.
