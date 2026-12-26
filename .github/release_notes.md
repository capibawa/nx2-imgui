The cheats menu now runs cheat codes from files and shows the memory around a value, long lists have a search, and there are 13 new examples for developers.

**Replace `nx2-imgui.nso` and all plugins.** Then press "Replace it" in the cheats menu, once in each game you use cheats in, and restart the game.

## What's new

- **Cheat codes:** the cheats menu runs codes in Atmosphère's format and lets you turn them on one by one. [Here's how to use them](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/plugins/cheats/README.md#cheat-codes).
- **Memory viewer:** tap an address in the cheats menu and press "View memory" to see the values around it, and to change or freeze them.
- **Search:** lists of more than 10 cheat codes, mods or games have a search field.
- **Keyboard:** hold a letter to choose an accented one, like é, ñ or ł. The keyboard also shows the name of the field you're typing in.
- **Button icons:** the keyboard and "Back" buttons show which button to press.
- **Letters:** ś, Cyrillic letters and some others are no longer larger than the rest.
- **Touch and controller:** switching between them works better, and the right stick also scrolls the window around a list.
- **Fixes:** a number you changed in the cheats menu no longer goes back to its old value, and the mods menu no longer gets stuck on "Updating..." when you copy files. All menus also have many small fixes to their look.

## Download

Extract the zip, copy `kaihen` and `switch` to the SD card and restart kaiHEN. The [README](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/README.md#installing) says what each file does, so you can leave out what you don't need.

- You need kaiHEN from December 19, 2026 or later. Its last release, 20261201.1, is older, so [build it from source](https://github.com/ouncebrew/kaihen).
- Remove Ultrahand first, unless you only want the app or game mods.

## For developers

- **Examples:** there are 13 new [apps](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/docs/apps.md), [plugins](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/docs/plugins.md) and [game mods](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/docs/game-mods.md), like a file picker, a clock and a graph of frame times. They aren't in the zip, so [build them](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/README.md#building) to try them.
- **Game mods:** ImGui now also works in games with a newer SDK, where nothing showed up before, and can use the console's fonts. With LibHakkun, you now also need an [`svcCloseHandle`](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/docs/game-mods.md#a-mod-you-already-have).
- **Text fields:** the keyboard's accented letters take two bytes each. It also shows the field's label, even one that is hidden with `##`.
- **New functions:** `Links_Replace` and `Links_Find` in `links.h`, `BackButton` and `DrawButtonIcon` in `theme.h`, and `FindModules` and `ReadBuildId` in `game.h`.

To update a project of your own, copy `include/`, `src/common/`, and `src/plugin/` or `src/mod/` again. Plugins built for 0.6.0 still work. In this repository, `examples/homebrew` and `make homebrew` are now `examples/app` and `make apps`, and the Docker image has to be built again.
