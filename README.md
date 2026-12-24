# nx2-imgui

[Dear ImGui](https://github.com/ocornut/imgui) for Switch 2 homebrew. It has backends for [drako3d](https://github.com/ouncebrew/drako3d) and libounce, and an overlay that shows the windows of [kaiHEN](https://github.com/ouncebrew/kaihen) plugins on top of games and the HOME menu.

![Using the Dear ImGui demo app with the Joy-Con 2 mouse](docs/demo-app.webp)

![The three layouts of the FPS overlay, and its settings](docs/fps.webp)

- **Apps** render on the GPU with drako3d. They get input from controllers, touch, the Joy-Con 2 mouse and the software keyboard.
- **Plugins** run in their own process and send their draw data to the overlay, which rasterizes it on the CPU. They can have a menu, and a HUD that stays on screen while you play.
- **Game mods** run inside of the game as an exefs module, and render on the GPU with its NVN device. This is experimental and was only tested in Mario Kart World.

This is for developers. For an overlay menu with themes and packages, use [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay). The two don't work together.

## Installing

1. Update kaiHEN. You need a version from December 19, 2026 or later. Its last release, 20261201.1, is older, so [build it from source](https://github.com/ouncebrew/kaihen).
2. Remove Ultrahand (`nx-ovlloader` or `ovll`) from `/kaihen/plugins`, if you have it.
3. Download the zip from [Releases](https://github.com/capibawa/nx2-imgui/releases) and copy its folders to the SD card. You can leave out the plugins you don't want.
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

The FPS and cheat plugins need kaiHEN's attach module, which is only in Switch 2 games.

If something doesn't work, look at the logs in `/logs` on the SD card.

To delete the cheat plugin, [remove it from your games](plugins/cheats/README.md#removing-it) first.

## Using it in your app

Add `imgui_impl_drako3d` and `imgui_impl_ounce` from `backends/`, and Dear ImGui 1.93.1 or later, to your project. Compile with `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS` and link `-ldrako3d -lnx`.

[The demo app](examples/homebrew/demo/main.cpp) shows the setup and the frame loop. To draw a texture of your own, register its `dk::ImageView`:

```cpp
const dk::ImageView view{image};
ImTextureID id = ImGui_ImplDrako3d_AddTexture(&view);
ImGui::Image(id, ImVec2(256, 256));
```

Things to know:

- `DisplaySize` is always 1280x720. `DisplayFramebufferScale` follows the resolution of the window.
- `ImGui_ImplDrako3d_RenderDrawData` waits for the fence of an earlier frame. Submit, then present or flush before you call it again, or it hangs.
- Render to a `_Unorm` format. sRGB and HDR formats show the wrong colors.
- The software keyboard doesn't open for text over 500 characters.
- USB keyboards and mice don't work.

## Using it in your plugin

Put a `main.cpp` like the one below into `examples/plugin/my-plugin/`, and [`make`](#building) builds `nx2-imgui-my-plugin.nso`.

```cpp
#include "imgui.h"
#include "nx2-imgui/overlay.h"

static void DrawMenu()
{
    ImGui::Begin("My plugin");
    ImGui::Text("Hello");
    ImGui::End();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "my-plugin";
    info.DrawMenu = DrawMenu;
    return Overlay_Run(info);
}
```

Users need `nx2-imgui.nso` too.

To use it in a project of your own:

1. Copy `include/`, `src/common/` and `src/plugin/`, and keep their folder structure. Add Dear ImGui 1.93.1 or later.
2. Put `include/` and Dear ImGui on the include path.
3. Compile all of it, Dear ImGui too, with `-std=gnu++20 -DIMGUI_USER_CONFIG='"nx2-imgui/imgui_config.h"'`.
4. Link `-lkaihen_plugin -lounce_core`.
5. Remove your own `__appInit`, `__appExit`, `__nx_applet_type` and `pluginRuntimeInitialize`, if you have them. `Overlay_Run` does that part, and runs until `Overlay_Stop`.

What else there is:

- `DrawHud` draws windows that stay on screen in games, like in [the FPS plugin](plugins/fps/main.cpp). It's called every `HudIntervalMs`, 500 by default, and for each frame while your menu is open. Set `HudOutsideGames` to show them everywhere.
- `Overlay_LoadSettings` and `Overlay_SaveSettings` keep settings in `/config/<name>/config.ini`. Call them from `DrawMenu` or `DrawHud`, not before `Overlay_Run`.
- [`theme.h`](include/nx2-imgui/theme.h) has the colors and widgets of our plugins.
- [`game.h`](include/nx2-imgui/game.h) reads and writes the code and data of the running game, but not its heap.

Things to know:

- `DisplaySize` is always 1280x720, and the overlay draws at 1920x1080.
- The game keeps running while the menu is open, but gets no input.
- Large areas that change in each frame are slow, because the CPU draws them.
- Only ImGui's own font textures work. Draw callbacks are ignored.
- The vertices, indices and new glyphs of a frame have to fit into 2 MB.
- The heap has 6 MB, and 2 MB of it are for the draw data. Define `__nx_heap_size` for more, as a multiple of 2 MB.
- Text fields open a keyboard with ASCII characters. It doesn't open for `InputTextMultiline`.
- Screenshots don't include the overlay.

## Using it in your game mod

LayeredFS mods can show windows inside of their game, for example to debug them. The code is the same as for a plugin. See [ImGui inside of a game](docs/game-mods.md).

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
