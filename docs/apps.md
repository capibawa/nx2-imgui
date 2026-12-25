# ImGui in an app

For homebrew apps that draw with [drako3d](https://github.com/ouncebrew/drako3d).

Add `imgui_impl_drako3d` and `imgui_impl_ounce` from `backends/`, and Dear ImGui 1.93.1 or later, to your project. Compile with `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS` and link `-ldrako3d -lnx`.

[The demo app](../examples/homebrew/demo/main.cpp) shows the setup and the frame loop.

## Your own textures

Register the texture's `dk::ImageView` to get an ID for `ImGui::Image`:

```cpp
const dk::ImageView view{image};
ImTextureID id = ImGui_ImplDrako3d_AddTexture(&view);
ImGui::Image(id, ImVec2(256, 256));
```

## Limits

- `DisplaySize` is always 1280x720. `DisplayFramebufferScale` follows the resolution of the window.
- `ImGui_ImplDrako3d_RenderDrawData` waits for the fence of an earlier frame. Submit, then present or flush before you call it again, or it hangs.
- Render to a `_Unorm` format. sRGB and HDR formats show the wrong colors.
- The software keyboard doesn't open for text over 500 characters.
- USB keyboards and mice don't work.
