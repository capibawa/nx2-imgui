# ImGui in an app

For homebrew apps that draw with [drako3d](https://github.com/ouncebrew/drako3d).

Add `imgui_impl_drako3d` and `imgui_impl_ounce` from `backends/`, and Dear ImGui 1.93.1 or later, to your project. Compile with `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS` and link `-ldrako3d -lnx`.

[`app.h`](../examples/homebrew/common/app.h) has the setup and the frame loop of the examples:

| Example | What it shows |
|---|---|
| [`demo`](../examples/homebrew/demo/main.cpp) | The Dear ImGui demo |
| [`image`](../examples/homebrew/image/main.cpp) | A picture from a PNG file |
| [`input`](../examples/homebrew/input/main.cpp) | Sticks, buttons, motion, touch and mouse, shared with ImGui |
| [`scene`](../examples/homebrew/scene/main.cpp) | A 3D cube below the windows, with its own shaders |

Put a `main.cpp` into `examples/homebrew/my-app/`, and [`make`](../README.md#building) builds `nx2-imgui-my-app-debug.nro`. Files in its `romfs/` folder are at `romfs:/` after `romfsInit()`.

## Drawing below the windows

Draw your own content before you call `ImGui_ImplDrako3d_RenderDrawData`. It changes the shaders, buffers, states, viewport and scissor, so set yours again in each frame, like `app.h` and the scene example.

## Your own textures

Register the texture's `dk::ImageView` to get an ID for `ImGui::Image`:

```cpp
const dk::ImageView view{image};
ImTextureID id = ImGui_ImplDrako3d_AddTexture(&view);
ImGui::Image(id, ImVec2(256, 256));
```

The image example also loads the file and copies it to the GPU.

## Input

- ImGui uses the controller while `ImGuiConfigFlags_NavEnableGamepad` is set. Remove the flag while your app needs the controller.
- Touches and clicks on a window are for ImGui. Ignore them in your app while `io.WantCaptureMouse` is true.

## Limits

- `DisplaySize` is always 1280x720. `DisplayFramebufferScale` follows the resolution of the window.
- `ImGui_ImplDrako3d_RenderDrawData` waits for the fence of an earlier frame. Submit, then present or flush before you call it again, or it hangs.
- Render to a `_Unorm` format. sRGB and HDR formats show the wrong colors.
- The software keyboard doesn't open for text over 500 characters.
- USB keyboards and mice don't work.
