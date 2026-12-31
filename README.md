# nx2-imgui

nx2-imgui is [Dear ImGui](https://github.com/ocornut/imgui) for Switch 2 homebrew. You can use it in [your own apps, plugins and game mods](#for-developers).

It also comes with ready-to-install [kaiHEN](https://github.com/ouncebrew/kaihen) plugins. They show the frame rate while you play, run cheats, change the speed and frame rate of games, turn mods on and off, back up your saves and more. Their menus open on top of games and the HOME menu.

![Using the Dear ImGui demo app with the Joy-Con 2 mouse](docs/demo-app.webp)

![The three layouts of the FPS overlay, and its settings](docs/fps.webp)

If you want an overlay menu with themes and packages, use [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay) instead. The two don't work together, so you have to pick one.

## Installing

1. Install [kaiHEN 1.0.0](https://github.com/ouncebrew/kaihen/releases/latest) or later.
2. If you have Ultrahand, remove it (`nx-ovlloader` or `ovll`) from `/kaihen/plugins`. If you only want the demo app or game mods, you can keep it.
3. Download the [latest release](https://github.com/capibawa/nx2-imgui/releases/latest), extract it and copy the `kaihen` and `switch` folders to the SD card. Leave out any [plugins](#plugins) you don't want.
4. Restart kaiHEN.

### Using the menu

Press **ZL + ZR + -** to open the list of plugins, or hold **C** for half a second if your controller has that button. Either one also closes the menu, and so does sleep mode. **B** goes back a page, and closes the menu when there's no page left to go back to. You can also use touch, or the Joy-Con 2 as a mouse.

![The list of plugins, with Plugin details and Settings below it](docs/menu.png)

Holding **C** can also go straight to a plugin. If only one plugin has a menu, **C** opens that one. Otherwise, choose a plugin under "Hold C to open" in the settings.

**ZL + ZR + -** always opens the list. Below the plugins, you'll find:

- **Plugin details** shows the version, author, repository and log of each plugin.
- **Settings** has the [menu theme](docs/menu-settings.png), which follows the console's dark or light theme unless you choose one. Under **Updates**, you can [install new versions](docs/updates.png) of nx2-imgui and its plugins, or turn on automatic checks. To update from v0.10.0, choose the version at the bottom of the menu.

### Troubleshooting

Open "Plugin details" and press "View log". If the plugin isn't running, its log is in `/logs` on the SD card.

## Plugins

These are the files in `kaihen/plugins`. You always need the first one, because it draws the windows of the others.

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

### Related projects

- [TalNX2](https://github.com/Talixme/TalNX2) by Talixme is a Windows program for editing the memory and code of a running game, with a debugger and hooks. Cheats made with it get a menu on the console, which works without the PC.

## For developers

You can use nx2-imgui in three places:

- **Apps** draw on the GPU with [drako3d](https://github.com/ouncebrew/drako3d). They work with controllers, touch, the Joy-Con 2 mouse and the software keyboard.
- **Plugins** can have a menu, and a HUD that stays on screen while you play. Each one runs in its own process and sends what it wants to show to the overlay, which draws it on the CPU.
- **Game mods** run inside the game as an exefs module and draw on the GPU with the game's NVN device. This is experimental and has only been tested in a few games.

All three can also send [notifications](docs/plugins.md#notifications), short messages that the overlay shows over games and the HOME menu.

The quickest way to start is to copy the [starter](https://github.com/capibawa/nx2-imgui-starter), which has one of each, ready to build.

If you only need the backends, there's one each for drako3d, libounce and NVN. These pages explain the rest:

- [ImGui in an app](docs/apps.md)
- [ImGui in a plugin](docs/plugins.md)
- [ImGui inside a game](docs/game-mods.md), from a LayeredFS mod
- [Theme and controls](docs/theme.md), to make any of them look and work like the menus here
- [Examples](examples/README.md) of all three, with clips

## Building

You need Docker.

```sh
docker build -t nx2-imgui .
docker run --rm -v "${PWD}:/work" nx2-imgui make -j4
```

This builds everything into `dist/`: the overlay, all plugins, and the example apps, plugins and mods. To build only part of it, use `make overlay`, `make apps` or `make mods`.

Apps are built with drako3d's debug checks. `make apps RELEASE=1` leaves them out. To run the tests on your PC, with ASan and UBSan, use `make -j4 check`.

## License

[MIT](LICENSE). The licenses of the libraries are in [licenses.txt](licenses.txt).
