# nx2-imgui

[Dear ImGui](https://github.com/ocornut/imgui) for Switch 2 homebrew. Use it in your own app, or show it on top of games and the HOME menu with a [kaiHEN](https://github.com/ouncebrew/kaihen) plugin.

![Dear ImGui on a Switch 2](docs/screenshot.webp)

![The FPS overlay on top of a game](docs/fps-overlay.webp)

Apps get:

- Touch, controllers and the Joy-Con 2 mouse
- A software keyboard for text fields
- The system fonts, with Japanese, Chinese, Korean and the button symbols

Plugins get touch and controllers, and can keep windows on screen while you play. Several can run at the same time.

This is for developers. For a full overlay menu with themes and packages, use [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay). The two don't work together.

## Building

You need Docker.

```sh
docker build -t nx2-imgui .
docker run --rm -v "${PWD}:/work" nx2-imgui make -j
```

| File | What it is |
|---|---|
| `nx2-imgui-demo-debug.nro` | App with the ImGui demo |
| `nx2-imgui.nso` | The overlay, which all plugins need |
| [`nx2-imgui-demo.nso`](examples/overlay/demo/README.md) | Plugin with the ImGui demo |
| [`nx2-imgui-fps.nso`](examples/overlay/fps/README.md) | Plugin that shows the frame rate, load, temperatures and battery |
| [`nx2-imgui-cheats.nso`](examples/overlay/cheats/README.md) | Plugin that finds, changes and freezes values in games |
| [`nx2-imgui-plugins.nso`](examples/overlay/plugins/README.md) | Plugin that starts and stops other plugins |

`make homebrew RELEASE=1` builds the app without debug checks. `make check` runs the tests.

## Running the app

Copy the `.nro` to `/switch` and start it from hbmenu. Press + to exit.

## Running a plugin

1. Remove Ultrahand (`nx-ovlloader` or `ovll`) from `/kaihen/plugins`, if it exists.
2. Copy `nx2-imgui.nso` and the plugins you want to `/kaihen/plugins`.
3. Restart kaiHEN.
4. Hold **C** for half a second to open or close the menu. If your controller has no C button, press **ZL + ZR + -**.

All nx2-imgui plugins need kaiHEN from December 19, 2026 or later. The FPS and cheat plugins only work in Switch 2 games.

Before you delete the cheat plugin, close the game and press "Remove from all games" in its menu, or its helper stays in your games.

If something doesn't work, look at the logs in `/logs` on the SD card, like `nx2-imgui.log`.

## Using it in your app

Add `backends/` and Dear ImGui 1.93.1 or later to your project. Compile with `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS` and link `-ldrako3d -lnx`.

See [examples/homebrew/demo/main.cpp](examples/homebrew/demo/main.cpp). To draw your own texture:

```cpp
const dk::ImageView view{image};
ImTextureID id = ImGui_ImplDrako3d_AddTexture(&view);
ImGui::Image(id, ImVec2(256, 256));
```

Things to know:

- Positions and sizes are for a 1280x720 screen, but it's drawn at the full resolution.
- Submit and present before you call `ImGui_ImplDrako3d_RenderDrawData` again, or it waits forever.
- Render to a `_Unorm` format. sRGB and HDR don't work.
- Raise `MaxTextures` if you use more than 64 textures, or the app aborts.
- The software keyboard doesn't open for text over 500 characters.
- USB keyboards and mice don't work.

## Using it in your plugin

Add `overlay/` and Dear ImGui 1.93.1 or later to your project. Compile as C++20 with `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS` and link `-lkaihen_plugin -lounce_core`.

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

Set `DrawHud` for windows that stay on screen while you play, like in [examples/overlay/fps/main.cpp](examples/overlay/fps/main.cpp). They only show in games, unless you set `HudOutsideGames`.

`Overlay_LoadSettings` and `Overlay_SaveSettings` keep your settings in `/config/<name>/config.ini`.

Things to know:

- Positions and sizes are for a 1280x720 screen.
- The game keeps running while the menu is open, but gets no input.
- The CPU draws everything, so large moving things are slow.
- Text fields and your own textures don't work.
- Screenshots don't include the overlay.

## License

[MIT](LICENSE)
