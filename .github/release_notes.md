There's a new plugin, Save Backups, which backs up your save each time you close a game. Game Speed is now called Game Tuner and can change the frame rate too, but you have to replace the old plugin yourself. All menus have a new look.

## Updating

Open "Settings" in the menu and then "Updates". When the update is installed, press "Restart plugins" there. If a game is open, close it and start it again. If you have 0.11.0 or older, [the 0.12.0 notes](https://github.com/capibawa/nx2-imgui/releases/tag/v0.12.0) say how to update.

The menu only updates plugins you already have, so you have to copy these two from the zip to `kaihen/plugins` yourself:

- **Save Backups:** `nx2-imgui-save-backups.nso`
- **Game Tuner:** `nx2-imgui-game-tuner.nso`. If you have Game Speed, delete `nx2-imgui-game-speed` from that folder first, because the two get in each other's way.

Restart kaiHEN afterwards. Game Tuner doesn't take over your settings from Game Speed, so turn on "Use in this game" again in each game and restart it.

## What's new

- **Save Backups:** when you close a game, its save is backed up, and you can restore it from the menu later. The last 20 backups of each save are kept, and you can keep others for good. If you swap games with SeedSwap, nx2-layered or nx2-flow, a backup is listed under the game you played. After you install the plugin, press "Back up all" to have a backup of every game. [Its page](https://github.com/capibawa/nx2-imgui/blob/v0.13.0/plugins/save-backups/README.md) explains the rest.
- **Frame rate:** in Game Tuner, you can choose 60 or 120 fps for a game, or hold it at 30 or 40. Some games limit the frame rate themselves or run at the wrong speed when you change it, and those need a [patch](https://github.com/capibawa/nx2-imgui/blob/v0.13.0/plugins/game-tuner/README.md#patches). The plugin doesn't come with any.
- **Speed in more games:** Game Tuner also works with games that use Vulkan or OpenGL, and with some others that Game Speed couldn't change.
- **New look:** the menus are redesigned, and they fade in and out.
- **Sleep mode:** the menu closes when the console goes to sleep.
- **Crashes:** some games crashed with the FPS plugin, Game Speed or the ImGui Demo mod, and that's fixed. The menu doesn't update mods, so if you use the ImGui Demo mod, replace it with the one from the zip.

## Limitations

- On a TV, and in games that use Vulkan or OpenGL, 60 fps is the most you can get, and 40 fps doesn't work.
- The frame counter and Game Tuner don't work with 32-bit games and some others.
- Save Backups only backs up saves that are on the console. With nx2-layered and nx2-flow, games normally save to the SD card, and those saves aren't backed up.

## Download

If you're new here, extract the zip, copy `kaihen` and `switch` to the SD card and restart kaiHEN. You can leave out what you don't need. The [README](https://github.com/capibawa/nx2-imgui/blob/v0.13.0/README.md#plugins) says what each file does.

- You need [kaiHEN 1.0.0](https://github.com/ouncebrew/kaihen/releases/latest) or later.
- Ultrahand doesn't work together with this menu, so remove it first. If you only want the demo app or game mods, you can keep it.

## For developers

- **Notifications:** with `Overlay_Notify`, a plugin, game mod or app can show a short message at the top of the screen. Your users need 0.13.0 to see it. [The guide](https://github.com/capibawa/nx2-imgui/blob/v0.13.0/docs/plugins.md#notifications) has the details.
- **Theme:** your windows get the new look when you rebuild your project. `Theme::WindowPadding` is now 20 instead of 16, so check windows that have a fixed size.
- **Game mods:** the fix for the crashes is in `src/mod/`, so copy the new version and rebuild your mod.
- **Compatibility:** existing plugins keep working without a rebuild. Plugins that you build with 0.13.0 also run with `nx2-imgui.nso` 0.12.0, but can't show notifications there.

To update your own project, delete `include/nx2-imgui/`, `src/common/`, and `src/plugin/` or `src/mod/`, and copy the new ones. An app that shows notifications [needs `src/app/` too](https://github.com/capibawa/nx2-imgui/blob/v0.13.0/docs/apps.md#notifications).
