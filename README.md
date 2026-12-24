# nx2-imgui

[Dear ImGui](https://github.com/ocornut/imgui) for Switch 2 homebrew. Use it in your own app, or show it on top of games and the HOME menu with a [kaiHEN](https://github.com/ouncebrew/kaihen) plugin.

![Dear ImGui on a Switch 2](docs/screenshot.webp)

![The FPS overlay on top of a game](docs/fps-overlay.webp)

- **Apps** get touch, controllers, the Joy-Con 2 mouse and a software keyboard.
- **Plugins** get touch and controllers, and can keep windows on screen while you play.

This is for developers. For an overlay menu with themes and packages, use [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay). The two don't work together.

## Building

You need Docker.

```sh
docker build -t nx2-imgui .
docker run --rm -v "${PWD}:/work" nx2-imgui make -j
```

| File | What it is |
|---|---|
| `nx2-imgui-demo-debug.nro` | App with the Dear ImGui demo |
| `nx2-imgui.nso` | The overlay, needed by all plugins |
| [`nx2-imgui-demo.nso`](examples/overlay/demo/README.md) | Shows the Dear ImGui demo |
| [`nx2-imgui-fps.nso`](plugins/fps/README.md) | Shows the frame rate, load, temperature and battery |
| [`nx2-imgui-cheats.nso`](plugins/cheats/README.md) | Finds and changes numbers in games |
| [`nx2-imgui-mods.nso`](plugins/mods/README.md) | Turns game mods on and off |
| [`nx2-imgui-ftp.nso`](plugins/ftp/README.md) | Copies files between the SD card and a PC over the network |
| [`nx2-imgui-plugins.nso`](plugins/plugins/README.md) | Starts and stops plugins |

`make homebrew RELEASE=1` builds the app without debug checks. `make check` runs the tests.

## Running the app

Copy the `.nro` to `/switch` and start it from hbmenu.

## Running a plugin

1. Remove Ultrahand (`nx-ovlloader` or `ovll`) from `/kaihen/plugins`, if you have it.
2. Copy `nx2-imgui.nso` and the plugins you want to `/kaihen/plugins`.
3. Restart kaiHEN.
4. Hold **C** for half a second to open or close the menu, or press **ZL + ZR + -** if your controller has no C button.

You need kaiHEN from December 19, 2026 or later. The FPS and cheat plugins only work in Switch 2 games.

If something doesn't work, look at the logs in `/logs` on the SD card.

To delete the cheat plugin, [remove it from your games](plugins/cheats/README.md#removing-it) first.

## Using it in your app

Add `backends/` and Dear ImGui 1.93.1 or later to your project. Compile with `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS` and link `-ldrako3d -lnx`.

See [the demo app](examples/homebrew/demo/main.cpp) for an example. To draw your own texture:

```cpp
const dk::ImageView view{image};
ImTextureID id = ImGui_ImplDrako3d_AddTexture(&view);
ImGui::Image(id, ImVec2(256, 256));
```

Things to know:

- Positions and sizes are for a 1280x720 screen, but everything is drawn at full resolution.
- Submit and present before you call `ImGui_ImplDrako3d_RenderDrawData` again, or it hangs.
- Render to a `_Unorm` format, not sRGB or HDR.
- The software keyboard doesn't open for text over 500 characters.
- USB keyboards and mice don't work.

## Using it in your plugin

Put a `main.cpp` like the one below into `examples/overlay/my-plugin/`, and `make` builds `nx2-imgui-my-plugin.nso`.

Or add `overlay/` and Dear ImGui 1.93.1 or later to your own project. Compile everything, ImGui's files too, as C++20 with `-DIMGUI_USER_CONFIG='"imgui_config.h"'`, and link `-lkaihen_plugin -lounce_core`.

```cpp
#include "imgui.h"
#include "overlay.h"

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

- `DrawHud` draws windows that stay on screen in games, like in [the FPS plugin](plugins/fps/main.cpp). Set `HudOutsideGames` to show them everywhere.
- `Overlay_LoadSettings` and `Overlay_SaveSettings` keep settings in `/config/<name>/config.ini`.
- [`theme.h`](overlay/theme.h) makes your plugin look like ours.
- [`game.h`](overlay/game.h) reads and changes the running game's code and data.

Things to know:

- Positions and sizes are for a 1280x720 screen.
- The game keeps running while the menu is open, but gets no input.
- Large moving things are slow, because the CPU draws them.
- Text fields open a keyboard with US letters and symbols. It doesn't open for fields with several lines.
- Your own textures don't work.
- Screenshots don't include the overlay.

## License

[MIT](LICENSE)
