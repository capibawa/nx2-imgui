This release fixes a white flicker when you close the menu. For developers, there's now a starter for apps, plugins and game mods.

**If you have 0.9.0, you only need to replace `nx2-imgui.nso`.** Your plugins and the cheat helper in your games can stay as they are. If you have an older version, replace all files and read [the 0.9.0 notes](https://github.com/capibawa/nx2-imgui/releases/tag/v0.9.0) too.

## What's new

- **Closing the menu:** the screen no longer flickers white for a moment.

## Download

Extract the zip, copy `kaihen` and `switch` to the SD card and restart kaiHEN. The [README](https://github.com/capibawa/nx2-imgui/blob/v0.9.1/README.md#installing) says what each file does, so you can leave out what you don't need.

- You need kaiHEN from December 19, 2026 or later. Its last release, 20261201.1, is older, so [build it from source](https://github.com/ouncebrew/kaihen).
- Remove Ultrahand first, unless you only want the app or game mods.

## For developers

- **Starter:** to make your own app, plugin or game mod, copy the [starter](https://github.com/capibawa/nx2-imgui-starter). It has a small one of each, ready to build.
- **Game Speed:** this [example mod](https://github.com/capibawa/nx2-imgui/blob/v0.9.1/examples/README.md#game-speed) can now hide its label during the game, and it remembers its checkboxes. The speed still starts at 100%.

Nothing changed in the files that you copy into your own project, so you don't have to update them.
