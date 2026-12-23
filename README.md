# nx2-imgui

[Dear ImGui](https://github.com/ocornut/imgui) for Switch 2 homebrew. Use it in your own app, or show it on top of games and the HOME menu with a [kaiHEN](https://github.com/ouncebrew/kaihen) plugin.

In an app, drawn by the GPU:

![Dear ImGui on a Switch 2](docs/screenshot.webp)

On top of a game, here with the FPS plugin:

![The FPS overlay on top of a game](docs/fps-overlay.webp)

Apps get:

- Touch, controllers and the Joy-Con 2 mouse
- A software keyboard for text fields
- The system fonts, with Japanese, Chinese, Korean and the button symbols

Plugins get touch and controllers, and can keep windows on screen while you play or use the HOME menu. Several can run at the same time.

This is for developers who want ImGui in their own tools. For a full overlay menu with themes and packages, use [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay).

## Building

You need Docker.

```sh
docker build -t nx2-imgui .
docker run --rm -v "${PWD}:/work" nx2-imgui make -j
```

This builds the overlay and three examples:

| File | What it is |
|---|---|
| `nx2-imgui-demo-debug.nro` | App with the ImGui demo |
| `nx2-imgui.nso` | The overlay, which all plugins need |
| `nx2-imgui-demo.nso` | Plugin with the ImGui demo |
| `nx2-imgui-fps.nso` | Plugin that shows the frame rate and CPU load |

`make homebrew RELEASE=1` builds the app without debug checks, as `nx2-imgui-demo.nro`. `make check` runs the tests.

To add an example, make a folder with a `main.cpp` in `examples/homebrew/` or `examples/overlay/`.

## Running the app

Copy the `.nro` to `/switch` on your SD card and start it from hbmenu. Press + to exit.

## Running a plugin

1. Remove other overlays from `/kaihen/plugins`, like Ultrahand (`nx-ovlloader` or `ovll`), and plugins built with nx2-imgui 0.1.0.
2. Copy `nx2-imgui.nso` and the plugins you want to `/kaihen/plugins`.
3. Restart the console.
4. Hold **C** for half a second, or press **ZL + ZR + -**, to open or close the menu, in a game or on the HOME menu. With several plugins, pick one from the list. Use the D-pad and A, or touch.

The frame rate shows up a few seconds after a Switch 2 game starts. It needs kaiHEN from December 19, 2026 or later, with the attach module on (the default).

If something doesn't work, look at `/kaihen/nx2-imgui.log` and the log of the plugin, like `/kaihen/nx2-imgui-fps.log`.

## Using it in your app

Add `backends/` and Dear ImGui 1.93.1 or later to your project. Compile with `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS` and link `-ldrako3d -lnx`.

[examples/homebrew/demo/main.cpp](examples/homebrew/demo/main.cpp) is a complete app.

To draw your own texture:

```cpp
const dk::ImageView view{image};
ImTextureID id = ImGui_ImplDrako3d_AddTexture(&view);
ImGui::Image(id, ImVec2(256, 256));
```

Things to know:

- Positions and sizes are for a 1280x720 screen, so your layout looks the same in handheld and docked. It's still drawn at the full resolution.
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

Users need `nx2-imgui.nso` too. It draws the windows of all plugins.

Set `DrawHud` too for windows that stay on screen while you play, like in [examples/overlay/fps/main.cpp](examples/overlay/fps/main.cpp). They only show in games, unless you set `HudOutsideGames`.

Things to know:

- Positions and sizes are for a 1280x720 screen, both in handheld and docked. The overlay scales them for you.
- All plugins share the screen, so let users move or turn off what stays on it.
- The game gets no input while the menu is open, but it keeps running.
- The menu closes when you press HOME or the power button, or dock or undock.
- The CPU draws everything, but only what changed. Large moving things are slow.
- Text fields and your own textures don't work.
- Screenshots don't include the overlay.

## License

[MIT](LICENSE)
