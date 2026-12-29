With Lite Salt installed, the FPS plugin works with newer versions of kaiHEN again. Saved cheat codes can't get lost if their file is damaged, and ZL + ZR + - always opens the list of plugins.

**If you have 0.10.0 or later, you can update in the menu.** Open "Settings" and then "Updates". In 0.10.0, choose the version at the bottom of the menu instead. If only one of your plugins has a menu, these versions can't get there: replace the files in `kaihen/plugins` with the ones from the zip this time, and restart kaiHEN. Your settings, saved codes and the cheat helper in your games stay as they are. If you have an older version, replace all files in `kaihen/plugins` and read [the 0.10.0 notes](https://github.com/capibawa/nx2-imgui/releases/tag/v0.10.0) too.

## What's new

- **ZL + ZR + - always opens the list of plugins**, also if only one plugin has a menu. Before, there was no way to the settings, updates and logs then. Holding C still opens that plugin directly, or the one you chose in the settings.
- **FPS with a newer kaiHEN:** kaiHEN doesn't count the frames of games anymore since [December 28, 2026](https://github.com/ouncebrew/kaihen/pull/86). Install [Lite Salt](https://github.com/ppkantorski/Lite-Salt) (if it has no release yet, build it from source), restart the console and start the game again. It then also works in 64-bit Switch games. With an older kaiHEN, nothing changes.
- **FPS without a frame rate:** the GPU load, temperatures and battery stay on screen. The list of plugins shows what is missing, and the FPS menu what to do about it.
- **Cheats:** if the file with your saved codes is damaged or can't be read, "Save" doesn't replace it anymore. The menu shows which line is wrong, and "Retry" reads it again.

## Limitations

- With Lite Salt, there's no CPU load. It came from the counter that kaiHEN removed. Measuring it in another way needs more tests on the console, so it isn't in this version.

## Download

Extract the zip, copy `kaihen` and `switch` to the SD card and restart kaiHEN. The [README](https://github.com/capibawa/nx2-imgui/blob/v0.11.1/README.md#installing) says what each file does, so you can leave out what you don't need.

- You need kaiHEN from December 19, 2026 or later. If its last release is older, [build it from source](https://github.com/ouncebrew/kaihen).
- Remove Ultrahand first, unless you only want the app or game mods.
