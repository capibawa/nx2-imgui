# nx2-imgui

[Dear ImGui](https://github.com/ocornut/imgui) for Switch 2 homebrew. It has backends for [drako3d](https://github.com/ouncebrew/drako3d) and libounce, and an overlay that shows the windows of [kaiHEN](https://github.com/ouncebrew/kaihen) plugins on top of games and the HOME menu.

![Using the Dear ImGui demo app with the Joy-Con 2 mouse](docs/demo-app.webp)

![The three layouts of the FPS overlay, and its settings](docs/fps.webp)

- **Apps** render on the GPU with drako3d. They get input from controllers, touch, the Joy-Con 2 mouse and the software keyboard.
- **Plugins** run in their own process and send their draw data to the overlay, which rasterizes it on the CPU. They can have a menu, and a HUD that stays on screen while you play.
- **Game mods** run inside of the game as an exefs module, and render on the GPU with its NVN device. This is experimental and was only tested in a few games.

This is for developers. For an overlay menu with themes and packages, use [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay). The two overlays don't work together.

## Installing

1. Update kaiHEN. You need a version from December 19, 2026 or later. Its last release, 20261201.1, is older, so [build it from source](https://github.com/ouncebrew/kaihen).
2. If you have Ultrahand (`nx-ovlloader` or `ovll`), remove it from `/kaihen/plugins`. It only conflicts with our overlay, `nx2-imgui.nso`, so you can keep it if you only use the app or game mods.
3. Download the zip from [Releases](https://github.com/capibawa/nx2-imgui/releases) and copy its `kaihen` and `switch` folders to the SD card. You can leave out the plugins you don't want.
4. Restart kaiHEN.
5. Hold **C** for half a second to open or close the menu, or press **ZL + ZR + -** if your controller has no C button.

| File | What it is |
|---|---|
| `nx2-imgui-demo.nro` | App with the Dear ImGui demo, for hbmenu |
| `nx2-imgui.nso` | The overlay, needed by all plugins |
| [`nx2-imgui-demo.nso`](examples/plugin/demo/README.md) | Plugin with the Dear ImGui demo |
| [`nx2-imgui-fps.nso`](plugins/fps/README.md) | Shows the frame rate, load, temperature and battery |
| [`nx2-imgui-cheats.nso`](plugins/cheats/README.md) | Finds and changes values in a game's memory |
| [`nx2-imgui-mods.nso`](plugins/mods/README.md) | Turns LayeredFS mods on and off |
| [`nx2-imgui-ftp.nso`](plugins/ftp/README.md) | FTP server for the SD card |
| [`nx2-imgui-plugins.nso`](plugins/plugins/README.md) | Starts and stops plugins |
| [`mods/ImGui Demo`](docs/game-mods.md#installing-the-demo) | Game mod with the Dear ImGui demo. It goes into the folder of a game |

The FPS and cheat plugins need kaiHEN's attach module, which is only in Switch 2 games.

If something doesn't work, look at the logs in `/logs` on the SD card.

To delete the cheat plugin, [remove it from your games](plugins/cheats/README.md#removing-it) first.

## Using it in your code

- [ImGui in an app](docs/apps.md)
- [ImGui in a plugin](docs/plugins.md)
- [ImGui inside of a game](docs/game-mods.md), from a LayeredFS mod

## Building

You need Docker.

```sh
docker build -t nx2-imgui .
docker run --rm -v "${PWD}:/work" nx2-imgui make -j
```

This builds the overlay, all plugins, the app and [`mod-demo.nso`](docs/game-mods.md), a game mod with the Dear ImGui demo.

The app has drako3d's debug checks. `make homebrew RELEASE=1` builds it without them. `make check` runs the tests on the PC, with ASan and UBSan.

## License

[MIT](LICENSE). The licenses of the libraries are in [licenses.txt](licenses.txt).
