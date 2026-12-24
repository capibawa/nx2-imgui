# nx2-imgui

[Dear ImGui](https://github.com/ocornut/imgui) for Switch 2 homebrew. Use it in your own app, or show it on top of games and the HOME menu with a [kaiHEN](https://github.com/ouncebrew/kaihen) plugin.

![Dear ImGui on a Switch 2](docs/screenshot.webp)

![The FPS overlay on top of a game](docs/fps-overlay.webp)

- **Apps** get touch, controllers, the Joy-Con 2 mouse, a software keyboard and the system fonts, including Japanese, Chinese and Korean.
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
| [`nx2-imgui-fps.nso`](examples/overlay/fps/README.md) | Shows the frame rate, load, temperature and battery |
| [`nx2-imgui-cheats.nso`](examples/overlay/cheats/README.md) | Finds and changes numbers in games |
| [`nx2-imgui-mods.nso`](examples/overlay/mods/README.md) | Turns game mods on and off |
| [`nx2-imgui-plugins.nso`](examples/overlay/plugins/README.md) | Starts and stops plugins |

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

To delete the cheat plugin, [remove it from your games](examples/overlay/cheats/README.md#removing-it) first.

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

- `DrawHud` draws windows that stay on screen in games, like in [the FPS plugin](examples/overlay/fps/main.cpp). Set `HudOutsideGames` to show them everywhere.
- `Overlay_LoadSettings` and `Overlay_SaveSettings` keep settings in `/config/<name>/config.ini`.

Things to know:

- Positions and sizes are for a 1280x720 screen.
- The game keeps running while the menu is open, but gets no input.
- Large moving things are slow, because the CPU draws them.
- Text fields and your own textures don't work.
- Screenshots don't include the overlay.

## License

[MIT](LICENSE)
