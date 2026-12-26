The overlay and its plugins now need less than half the memory, number fields have a number pad, FTP programs can copy more files at once, and there are three new examples for developers.

**Replace `nx2-imgui.nso` and all plugins.** Plugins from 0.9.0 don't work with an older `nx2-imgui.nso`. If you use the cheats plugin, open it once in each of your games, press "Replace it" and restart the game. If you skipped 0.8.0, also read [its notes](https://github.com/capibawa/nx2-imgui/releases/tag/v0.8.0).

## What's new

- **Memory:** the overlay and our plugins take about 34 MB together instead of 78, so more plugins fit. They only take more while they need it, like the FTP server while it's on.
- **Full memory:** if there isn't enough left to open a plugin's menu, the overlay tells you to stop another plugin.
- **Number pad:** number fields, like the port of the FTP server, open a number pad instead of the whole keyboard. The first digit you type replaces the old number.
- **FTP:** up to 12 connections work at once, so programs that copy several files in parallel no longer stall. The setting for it is gone.
- **Cheat codes:** a cheat with an endless loop no longer stops the ones after it, and the menu says which one it is.
- **Touch:** taps in our menus land where your finger is, even after another program changed the touchscreen's resolution.
- **Saving:** plugins no longer lose their settings if the console turns off twice in a row while they save.

## Download

Extract the zip, copy `kaihen` and `switch` to the SD card and restart kaiHEN. The [README](https://github.com/capibawa/nx2-imgui/blob/v0.9.0/README.md#installing) says what each file does, so you can leave out what you don't need.

- You need kaiHEN from December 19, 2026 or later. Its last release, 20261201.1, is older, so [build it from source](https://github.com/ouncebrew/kaihen).
- Remove Ultrahand first, unless you only want the app or game mods.

## For developers

- **Examples:** Game Speed is a mod that slows a game down, speeds it up or pauses it. Text Editor and Sound are apps, with headers to copy for saving text files and playing WAV files. [See all examples](https://github.com/capibawa/nx2-imgui/blob/v0.9.0/examples/README.md), which also look tidier now. File Log is gone, because Log does the same.
- **Memory:** a plugin's heap starts at 2 MB and grows when it has to. `__nx_heap_size` is now the most it can take.
- **Number fields:** `InputInt`, `InputFloat` and similar open the number pad by themselves. Set `ImGuiInputTextFlags_CharsHexadecimal` for hexadecimal numbers, so that it has A to F.
- **`theme.h`:** `BeginHud` starts a window that stays on screen during a game, in the corner you choose, and `ButtonIcon` shows a button of the controller in a line of text.
- **`mod.h`:** with `Mod_NeedsPicture`, a mod can pause the game and still show its menu.

To update a project of your own, copy `include/`, `src/common/`, and `src/plugin/` or `src/mod/` again. Plugins built for 0.6.0 to 0.8.0 still work.
