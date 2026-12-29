# nx2-imgui

[Dear ImGui](https://github.com/ocornut/imgui) for Switch 2 homebrew. It has backends for [drako3d](https://github.com/ouncebrew/drako3d) and libounce, and an overlay that shows the windows of [kaiHEN](https://github.com/ouncebrew/kaihen) plugins on top of games and the HOME menu.

![Using the Dear ImGui demo app with the Joy-Con 2 mouse](docs/demo-app.webp)

![The three layouts of the FPS overlay, and its settings](docs/fps.webp)

- **Apps** render on the GPU with drako3d. They get input from controllers, touch, the Joy-Con 2 mouse and the software keyboard.
- **Plugins** run in their own process and send their draw data to the overlay, which rasterizes it on the CPU. They can have a menu, and a HUD that stays on screen while you play.
- **Game mods** run inside of the game as an exefs module, and render on the GPU with its NVN device. This is experimental and was only tested in a few games.

For an overlay menu with themes and packages, use [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay). The two overlays don't work together.

## Installing

1. Install kaiHEN from December 19, 2026 or later. If its last release is older, [build it from source](https://github.com/ouncebrew/kaihen).
2. Remove Ultrahand (`nx-ovlloader` or `ovll`) from `/kaihen/plugins`, unless you only want the app or game mods.
3. Copy `kaihen` and `switch` from the [latest release](https://github.com/capibawa/nx2-imgui/releases/latest) to the SD card. You can leave out plugins you don't want.
4. Restart kaiHEN.

With a kaiHEN from after December 28, 2026, the FPS plugin needs [Lite Salt](plugins/fps/README.md#frame-rate-with-a-newer-kaihen) for the frame rate. Without it, it still shows the GPU load, temperatures and battery.

Press **ZL + ZR + -** to open the list of plugins, or hold **C** for half a second if your controller has it. Both also close the menu. **B** goes back, and closes the menu at the end. The menus also work with touch and the Joy-Con 2 as a mouse.

![The list of plugins, with Plugin details and Settings below it](docs/menu.png)

"Plugin details" shows the version, author, repository and log of each plugin.

If only one plugin has a menu, holding **C** opens that directly, without the list. If there are more, you can choose one at "Hold C to open" in the settings. **ZL + ZR + -** always opens the list, so you can get to the settings, updates and logs from there.

The menu has the dark or light theme of the console. To always use one of them, change "Menu theme" in the [settings](docs/menu-settings.png).

To update, open "Settings" and then ["Updates"](docs/updates.png). You can also turn on automatic checks there. In v0.10.0, choose the version at the bottom of the menu instead.

## Plugins

These are the files in `kaihen/plugins`:

| File | Description |
|---|---|
| `nx2-imgui.nso` | Draws the windows of all plugins (required) |
| [`nx2-imgui-fps.nso`](plugins/fps/README.md) | Shows the frame rate, load, temperatures and battery |
| [`nx2-imgui-cheats.nso`](plugins/cheats/README.md) | Finds, changes and freezes values in a game's memory, and runs cheat codes |
| [`nx2-imgui-mods.nso`](plugins/mods/README.md) | Turns LayeredFS mods on and off |
| [`nx2-imgui-ftp.nso`](plugins/ftp/README.md) | Runs an FTP server for the SD card |
| [`nx2-imgui-plugins.nso`](plugins/plugins/README.md) | Starts and stops plugins |
| [`nx2-imgui-demo.nso`](examples/plugin/demo/README.md) | Shows the Dear ImGui demo |

The demo is also in the zip as an app for hbmenu, `nx2-imgui-demo.nro`, and as [a game mod](docs/game-mods.md#installing-the-demo), `mods/ImGui Demo`.

The cheat plugin only works in Switch 2 games, and so does the FPS plugin with a kaiHEN from before December 28, 2026. If something doesn't work, press "View log" in "Plugin details". The logs of plugins that aren't running are in `/logs` on the SD card.

### From others

- [TalNX2](https://github.com/Talixme/TalNX2) by Talixme edits the memory and code of a running game from a Windows PC, with a debugger and hooks. The cheats you make with it get a menu on the console that works without the PC.

## Using it in your code

To start your own app, plugin or game mod, copy the [starter](https://github.com/capibawa/nx2-imgui-starter). It has one of each, ready to build.

- [ImGui in an app](docs/apps.md)
- [ImGui in a plugin](docs/plugins.md)
- [ImGui inside of a game](docs/game-mods.md), from a LayeredFS mod
- [Theme and controls](docs/theme.md) of our menus, for all three
- [Examples](examples/README.md) of all three, with clips

## Building

You need Docker.

```sh
docker build -t nx2-imgui .
docker run --rm -v "${PWD}:/work" nx2-imgui make -j4
```

This builds the overlay, all plugins, and the example apps, plugins and mods. For only some of them, use `make overlay`, `make apps` or `make mods`.

The apps have drako3d's debug checks. `make apps RELEASE=1` builds them without. `make -j4 check` runs the tests on the PC, with ASan and UBSan.

## License

[MIT](LICENSE). The licenses of the libraries are in [licenses.txt](licenses.txt).
