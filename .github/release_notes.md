This release is for people who make game mods. The plugins only got borders around empty checkboxes, so if you just use those, you can stay on 0.7.0.

## Game mods

- **Hooks:** replace any function of the game, found by its first instructions, so your mod can survive game updates.
- **Shaders:** load your own shaders, compiled with uam2. This also works in mods without the rest of nx2-imgui.
- **Textures:** `ImGui::Image` shows the game's textures.
- **Memory viewer:** browse and change the game's memory in a window.
- **Log:** `Overlay_Log` works on any thread. It has a window with a filter, and is saved to the SD card.
- **Settings:** save settings and other files on the SD card, as in plugins.
- **Memory:** ImGui takes about 11 MB of the game's memory instead of 19.
- **Examples:** there are six new ones, and all of them now have the look of our plugins.

[The guide](https://github.com/capibawa/nx2-imgui/blob/v0.8.0/docs/game-mods.md) explains all of this.

## Updating

- **Plugins:** replace `nx2-imgui.nso` and all plugins. Then press "Replace it" in the cheats menu, once in each game you use cheats in, and restart the game.
- **Your own mod:** copy `include/`, `src/common/` and `src/mod/` again, and [the files from `backends/`](https://github.com/capibawa/nx2-imgui/blob/v0.8.0/docs/game-mods.md#a-mod-you-already-have), which are two more now. With LibHakkun, you also need a few more `svc` functions, listed there too.

You need kaiHEN from December 19, 2026 or later. Its last release, 20261201.1, is older, so [build it from source](https://github.com/ouncebrew/kaihen).
