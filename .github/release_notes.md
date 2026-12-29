The FPS plugin works with newer versions of kaiHEN again if you install Lite Salt. You can't lose your saved cheat codes anymore if their file is damaged, and ZL + ZR + - now always opens the list of plugins.

**If you have 0.10.0 or later, you can update in the menu.** Open "Settings" and then "Updates". In 0.10.0, choose the version at the bottom of the menu instead.

If only one of your plugins has a menu, you can't get to the updates in these versions. In that case, replace the files in `kaihen/plugins` with the ones from the zip and restart kaiHEN. Your settings, saved codes and the cheat helper in your games stay as they are.

If you have an older version, replace all files in `kaihen/plugins` and read [the 0.10.0 notes](https://github.com/capibawa/nx2-imgui/releases/tag/v0.10.0) too.

## What's new

- **ZL + ZR + - always opens the list of plugins**, even if only one plugin has a menu. Before, you couldn't get to the settings, updates and logs in that case. Holding C still opens that plugin right away, or the one you chose in the settings.
- **FPS with a newer kaiHEN:** since [December 28, 2026](https://github.com/ouncebrew/kaihen/pull/86), kaiHEN doesn't count the frames of games anymore. To see the frame rate again, install [Lite Salt](https://github.com/ppkantorski/Lite-Salt), restart the console and start the game again. If Lite Salt has no release yet, you have to build it from source. With it, you also see the frame rate in 64-bit Switch games. With an older kaiHEN, nothing changes.
- **FPS without a frame rate:** you still see the GPU load, temperatures and battery. The list of plugins shows what is missing, and the FPS menu tells you what to do about it.
- **Cheats:** if the file with your saved codes is damaged or can't be read, "Save" doesn't replace it anymore. The menu shows you which line is wrong. Once you've corrected it, press "Retry".

## Limitations

- With Lite Salt, you don't see the CPU load. It came from the counter that kaiHEN removed. We need more tests on the console to measure it in another way, so that isn't in this version.

## Download

Extract the zip, copy `kaihen` and `switch` to the SD card and restart kaiHEN. You can leave out what you don't need. The [README](https://github.com/capibawa/nx2-imgui/blob/v0.11.1/README.md#installing) says what each file does.

- You need [kaiHEN 1.0.0](https://github.com/ouncebrew/kaihen/releases/latest) or later.
- If you have Ultrahand, remove it first. You can keep it if you only want the app or game mods.
