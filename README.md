# nx2-imgui

[Dear ImGui](https://github.com/ocornut/imgui) backends for Switch 2 homebrew:

- `imgui_impl_drako3d` draws with [drako3d](https://github.com/ouncebrew/drako3d)
- `imgui_impl_ounce` handles input, text entry, screen size and fonts with [libounce](https://github.com/ouncebrew/libounce)

![The Dear ImGui demo window](docs/screenshot.png)

## Features

- Touch, controllers and Joy-Con 2 mouse
- Software keyboard for text fields
- System fonts, including Japanese, Chinese, Korean and the button symbols
- Handheld and docked, up to 4K and 120 Hz
- Your own textures, and your own drako3d drawing before and after ImGui

It works in homebrew apps (NROs). kaiHEN plugins and overlays inside games are not supported.

## Building

You need Docker. The first command takes a while because it builds the shader compiler.

```sh
docker build -t nx2-imgui .
docker run --rm -v "${PWD}:/work" nx2-imgui make -j
```

Copy `nx2-imgui-debug.nro` to `/switch` on your SD card and start it from hbmenu. Press + to exit.

| Command | What it does |
|---|---|
| `make` | Builds the example with drako3d's debug checks |
| `make RELEASE=1` | Builds the example without them |
| `make check` | Runs the tests on your PC |
| `make shaders` | Rebuilds the embedded shaders after you change `shaders/` |

The [Dockerfile](Dockerfile) lists everything you need to build without Docker.

## Using it in your app

You need Dear ImGui 1.93.1 or later. Add these to your project:

- the files in `backends/`
- `imgui.cpp`, `imgui_draw.cpp`, `imgui_tables.cpp` and `imgui_widgets.cpp` from Dear ImGui, plus `imgui_demo.cpp` for
  the demo window

Compile as C++17 with `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS`, and link `-ldrako3d -lnx`. Use `-ldrako3dd` instead of
`-ldrako3d` for debug builds.

Setup:

```cpp
ImGui::CreateContext();

ImGui_ImplOunce_InitInfo ounce_info = {};
ounce_info.Window = window;
ounce_info.Pad = &pad;
ounce_info.EnableJoyConMouse = true;
ounce_info.EnableSoftwareKeyboard = true;
Result rc = ImGui_ImplOunce_Init(&ounce_info);
if (R_SUCCEEDED(rc))
    rc = ImGui_ImplOunce_AddSharedFonts(20.0f);
if (R_FAILED(rc))
    diagAbortWithResult(rc);

ImGui_ImplDrako3d_InitInfo dk_info = {};
dk_info.Device = device;
dk_info.Queue = queue;
dk_info.FramesInFlight = 2;
ImGui_ImplDrako3d_Init(&dk_info);
```

Every frame:

```cpp
padUpdate(&pad);
rc = ImGui_ImplOunce_NewFrame();
if (R_FAILED(rc))
    diagAbortWithResult(rc);
// recreate the swapchain here if the window size changed

ImGui_ImplDrako3d_NewFrame();
ImGui::NewFrame();
ImGui::ShowDemoWindow();
ImGui::Render();

// acquire an image, bind it as the render target and clear it
ImGui_ImplDrako3d_RenderDrawData(ImGui::GetDrawData(), cmdbuf);
queue.submitCommands(cmdbuf.finishList());
queue.presentImage(swapchain, slot);
```

See [example/main.cpp](example/main.cpp) for a complete app.

To draw your own texture:

```cpp
const dk::ImageView view{image};
ImTextureID id = ImGui_ImplDrako3d_AddTexture(&view);
ImGui::Image(id, ImVec2(256, 256));
```

### Things to know

- Layout is always 1280x720 units, whatever the resolution.
- Use one command buffer slice and fence per frame, like the example. Acquiring an image doesn't wait for the GPU.
- Submit and present before you call `RenderDrawData` again, or it waits forever.
- Render to a `_Unorm` format. sRGB and HDR are not supported.
- `RenderDrawData` changes the 3D state. Bind your own again if you draw after it.
- The app aborts if you use more than `MaxTextures` textures (64 by default).
- The software keyboard doesn't open for text over 500 characters.
- USB keyboards and mice are not supported.

## License

[MIT](LICENSE)
