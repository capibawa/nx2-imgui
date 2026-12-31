# nx2-imgui

nx2-imgui is [Dear ImGui](https://github.com/ocornut/imgui) for Switch 2 homebrew. You can use it in [your own apps, plugins and game mods](#using-it-in-your-code).

It also comes with [kaiHEN](https://github.com/ouncebrew/kaihen) plugins that are ready to install. They show the frame rate while you play, run cheats, change the speed and frame rate of games, turn mods on and off, back up your saves and more, with menus that open on top of games and the HOME menu.

![Using the Dear ImGui demo app with the Joy-Con 2 mouse](docs/demo-app.webp)

![The three layouts of the FPS overlay, and its settings](docs/fps.webp)

If you're looking for an overlay menu with themes and packages, use [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay). It doesn't work together with our overlay, so you have to choose one of them.

## Installing

1. Install [kaiHEN 1.0.0](https://github.com/ouncebrew/kaihen/releases/latest) or later.
2. If you have Ultrahand, remove it (`nx-ovlloader` or `ovll`) from `/kaihen/plugins`. You can keep it if you only want the demo app or game mods.
3. Download our [latest release](https://github.com/capibawa/nx2-imgui/releases/latest), extract it and copy the `kaihen` and `switch` folders to the SD card. You can leave out [plugins](#plugins) you don't want.
4. Restart kaiHEN.

### Using the menu

Press **ZL + ZR + -** to open the list of plugins. If your controller has a **C** button, you can also hold that for half a second. Either one closes the menu again, and so does sleep mode. **B** takes you back a page, and closes the menu when there's nothing left to go back to. You can also use touch, or the Joy-Con 2 as a mouse.

![The list of plugins, with Plugin details and Settings below it](docs/menu.png)

Holding **C** can also open a plugin right away. It does that if only one plugin has a menu. If you have more, choose one at "Hold C to open" in the settings.

**ZL + ZR + -** always opens the list, and that's where you find these:

- **Plugin details** has the version, author, repository and log of each plugin.
- **Settings** has the [menu theme](docs/menu-settings.png), which follows the console's dark or light theme unless you choose one.
- **Updates**, in the settings, [installs new versions](docs/updates.png) of nx2-imgui and its plugins. You can turn on automatic checks there too. To update from v0.10.0, choose the version at the bottom of the menu.

### If something doesn't work

Open "Plugin details" and press "View log". If the plugin isn't running, its log is in `/logs` on the SD card.

## Plugins

These are the files in `kaihen/plugins`. You always need the first one, because it draws the windows of all the others.

| File | What it does |
|---|---|
| `nx2-imgui.nso` | Draws the windows of all plugins (required) |
| [`nx2-imgui-fps.nso`](plugins/fps/README.md) | Shows the frame rate, CPU and GPU load, temperatures and battery |
| [`nx2-imgui-cheats.nso`](plugins/cheats/README.md) | Finds, changes and freezes values in a game's memory, and runs cheat codes (only in Switch 2 games) |
| [`nx2-imgui-game-tuner.nso`](plugins/game-tuner/README.md) | Changes the speed and frame rate of games, or pauses them |
| [`nx2-imgui-mods.nso`](plugins/mods/README.md) | Turns LayeredFS mods on and off |
| [`nx2-imgui-save-backups.nso`](plugins/save-backups/README.md) | Backs up your saves when you close a game, and restores them |
| [`nx2-imgui-ftp.nso`](plugins/ftp/README.md) | Runs an FTP server for the SD card |
| [`nx2-imgui-plugins.nso`](plugins/plugins/README.md) | Starts and stops plugins |
| [`nx2-imgui-demo.nso`](examples/plugin/demo/README.md) | Shows the Dear ImGui demo |

The zip also has the demo as an app for hbmenu, `nx2-imgui-demo.nro`, and as [a game mod](docs/game-mods.md#installing-the-demo), `mods/ImGui Demo`.

### From others

- [TalNX2](https://github.com/Talixme/TalNX2) by Talixme is a Windows program for editing the memory and code of a running game, with a debugger and hooks. The cheats you make with it get a menu on the console, and that works without the PC.

## Using it in your code

You can use it in three places:

- **Apps** draw on the GPU with [drako3d](https://github.com/ouncebrew/drako3d). They work with controllers, touch, the Joy-Con 2 mouse and the software keyboard.
- **Plugins** can have a menu, and a HUD that stays on screen while you play. Each one runs in its own process and sends what it wants to show to our overlay, which draws it on the CPU.
- **Game mods** run inside of the game as an exefs module and draw on the GPU with the game's NVN device. This is experimental and was only tested in a few games.

All three can also send [notifications](docs/plugins.md#notifications), short messages that the overlay shows over games and the HOME menu.

The quickest way to start is to copy the [starter](https://github.com/capibawa/nx2-imgui-starter). It has one of each, ready to build.

If you only need the backends, there's one each for drako3d, libounce and NVN. These pages explain the rest:

- [ImGui in an app](docs/apps.md)
- [ImGui in a plugin](docs/plugins.md)
- [ImGui inside of a game](docs/game-mods.md), from a LayeredFS mod
- [Theme and controls](docs/theme.md), to make any of them look and work like our menus
- [Examples](examples/README.md) of all three, with clips

## Building

You need Docker.

```sh
docker build -t nx2-imgui .
docker run --rm -v "${PWD}:/work" nx2-imgui make -j4
```

This builds everything into `dist/`: the overlay, all plugins, and the example apps, plugins and mods. To build only a part of it, use `make overlay`, `make apps` or `make mods`.

Apps are built with drako3d's debug checks. Use `make apps RELEASE=1` to leave them out. To run the tests on your PC, with ASan and UBSan, use `make -j4 check`.

## License

[MIT](LICENSE). The licenses of the libraries are in [licenses.txt](licenses.txt).
