The cheats menu now runs cheat codes from files and shows the memory around a value, long lists have a search, and there are 13 new examples for developers.

**Replace `nx2-imgui.nso` and all plugins.** Then press "Replace it" in the cheats menu, once in each game you use cheats in, and restart the game. If you skipped a version, also read the notes of [0.5.0](https://github.com/capibawa/nx2-imgui/releases/tag/v0.5.0) and [0.6.0](https://github.com/capibawa/nx2-imgui/releases/tag/v0.6.0).

## What's new

- **Cheat codes:** the cheats menu runs codes in Atmosphère's format and lets you turn them on one by one. Each file is for one version of a Switch 2 game, and the menu shows where to put it. [Here's how to use them](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/plugins/cheats/README.md#cheat-codes).
- **Memory viewer:** games often keep related values next to each other, like your health and its maximum. In the cheats menu, tap an address and press "View memory" to see the values around it, and to change or freeze them.
- **Search:** lists of more than 10 cheat codes, mods or games have a search field.
- **Keyboard:** it shows the name of the field you're typing in. Hold a letter to choose an accented one, like é, ñ or ł, by touch or with a controller.
- **Button icons:** the keyboard and "Back" buttons show which button to press, with the console's own icons.
- **Letters:** some letters in plugins and the demo app were larger than the others, like ś or Cyrillic ones in the names of mods. Now they all have the same size, and Ó has its accent.
- **Touch and controller:** switching between them works better. You can tap right after you change a slider with a controller, and the controller then goes on from the row you tapped. The right stick now also scrolls the window around a list.
- **Cheats:** a number you just changed no longer goes back to its old value when you tap it again in the results.
- **Mods:** if you copy files of a mod while the menu is open, open its game in the menu again to use them. It used to stay on "Updating...".
- **Plugin manager:** a plugin also stops or starts if you close the menu right after pressing the button.
- **Look of the menus:** many small fixes, like a clearer highlight in the cheats menu and on the keyboard, and larger rows in drop-down lists.

## Download

Extract the zip and copy `kaihen` and `switch` to the SD card. You can leave out what you don't need.

| File | What it is | Folder |
|---|---|---|
| `nx2-imgui.nso` | The overlay, which all plugins need | `/kaihen/plugins` |
| `nx2-imgui-fps.nso` | Plugin that shows the frame rate, load, temperatures and battery | `/kaihen/plugins` |
| `nx2-imgui-cheats.nso` | Plugin that finds, changes and freezes values in games, and runs cheat codes | `/kaihen/plugins` |
| `nx2-imgui-mods.nso` | Plugin that turns game mods on and off | `/kaihen/plugins` |
| `nx2-imgui-ftp.nso` | Plugin that runs an FTP server for the SD card | `/kaihen/plugins` |
| `nx2-imgui-plugins.nso` | Plugin that starts and stops other plugins | `/kaihen/plugins` |
| `nx2-imgui-demo.nso` | Plugin with the ImGui demo | `/kaihen/plugins` |
| `nx2-imgui-demo.nro` | App with the ImGui demo | `/switch` |
| `mods/ImGui Demo` | Game mod with the ImGui demo | [Depends on the game](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/docs/game-mods.md#installing-the-demo) |

- Ultrahand only conflicts with our overlay, `nx2-imgui.nso`. If you use the overlay and its plugins, remove Ultrahand first. You can keep it if you only want the app or game mods.
- Restart kaiHEN after copying the files.
- You need kaiHEN from December 19, 2026 or later. Its last release, 20261201.1, is older, so [build it from source](https://github.com/ouncebrew/kaihen).
- The FPS and cheat plugins only work in Switch 2 games.
- FTP doesn't encrypt passwords or files, so only use it in a network you trust.
- Don't use KaiMods and the mods plugin for the same game. KaiMods can delete your mods' files.
- Before you delete the cheat plugin, close the game and press "Remove from all games" in its menu.

## For developers

- **Examples:** there are 13 new ones. They aren't in the zip, so [build them](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/README.md#building) to try them.
  - [Apps](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/docs/apps.md): a picture, input, a 3D scene, long work in a thread, a file picker and a download
  - [Plugins](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/docs/plugins.md): a clock, a controller display, game info and a stopwatch that you start with a button combination
  - [Game mods](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/docs/game-mods.md): a file log, live values and a graph of frame times
- **Your first app:** the app docs now start with a [minimal one](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/docs/apps.md#a-new-app) to copy.
- **ImGui inside of games:** game mods now also work in games with a newer SDK, where nothing showed up before. They also use the console's fonts, for letters and symbols that ImGui's font doesn't have. To try it in a game, use the demo mod in the zip. With LibHakkun, you now also need an [`svcCloseHandle`](https://github.com/capibawa/nx2-imgui/blob/v0.7.0/docs/game-mods.md#a-mod-you-already-have).
- **Text fields:** the keyboard types accented letters too. They're UTF-8, so each takes two bytes of your buffer. It also shows the field's label. If you hide a label with `##`, like `##Name`, it only shows up on the keyboard.
- **`links.h`:** in a game mod, `Links_Replace` replaces a function that the game imports from the SDK, and `Links_Find` gets the address of one.
- **`theme.h`:** `BackButton` and `DrawButtonIcon` show the console's button icons.
- **`game.h`:** `FindModules` lists the game's modules, and `ReadBuildId` reads their build IDs.

To get these changes in a project of your own, copy `include/`, `src/common/`, and `src/plugin/` or `src/mod/` again. Plugins you built for 0.6.0 still work without that. If you build this repository with Docker, build the image again first. `make homebrew` is now `make apps`, and `examples/homebrew` is `examples/app`.
