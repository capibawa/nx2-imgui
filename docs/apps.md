# ImGui in an app

This page is about Switch 2 homebrew apps that draw with [drako3d](https://github.com/ouncebrew/drako3d). You can start a new one, or add ImGui to [an app you already have](#adding-to-an-existing-app).

## Creating an app

Copy the [starter](https://github.com/capibawa/nx2-imgui-starter), which is ready to build. A small `app/main.cpp` looks like this:

```cpp
#include "app.h"

int main()
{
    App app;
    app.Create();
    while (app.BeginFrame())
    {
        ImGui::Begin("My app");
        ImGui::Text("Hello, press + to close");
        ImGui::End();
        app.EndFrame();
    }
    app.Destroy();
    return 0;
}
```

The setup and the frame loop are in [`app.h`](../examples/app/common/app.h). If the app has a `romfs/` folder, call `romfsInit()` and read its files from `romfs:/`.

For more code, see the [example apps](../examples/README.md#apps), which [`make`](../README.md#building) builds too. All of them except the demo use the [overlay theme and controls](theme.md).

## Adding to an existing app

1. Add `imgui_impl_drako3d` and `imgui_impl_ounce` from `backends/`, and Dear ImGui 1.93.1 or later.
2. Compile with `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS`, and link `-ldrako3d -lnx`.
3. Copy the setup and the frame loop from [`app.h`](../examples/app/common/app.h), [`fonts.h`](../examples/app/common/fonts.h) and [`swapchain.h`](../examples/app/common/swapchain.h).

If you write your own frame loop instead:

- Call `ImGui_ImplOunce_Init` before `hidInitializeTouchScreen`, and `padUpdate` before `ImGui_ImplOunce_NewFrame`.
- Check the `Result` of `ImGui_ImplOunce_Init` and `ImGui_ImplOunce_NewFrame`. The second one fails if the keyboard can't open, for example.
- Check the size of the console's window after `ImGui_ImplOunce_NewFrame`. If the console was docked or undocked while the keyboard was open, the swapchain needs the new size.

## Drawing behind windows

To draw something behind ImGui's windows, pass a function to `app.EndFrame()`. It's called right before ImGui draws, as in the [scene example](../examples/app/scene/main.cpp).

In your own loop, draw before you call `ImGui_ImplDrako3d_RenderDrawData`. That function changes the shaders, buffers, states, viewport and scissor, so set yours again in each frame. If you have your own descriptor sets, they also need a barrier with `DkInvalidateFlags_Descriptors` before you bind them again.

## Custom textures

Register the texture's `dk::ImageView` once to get an ID for `ImGui::Image`:

```cpp
const dk::ImageView view{image};
ImTextureID id = ImGui_ImplDrako3d_AddTexture(&view);
ImGui::Image(id, ImVec2(256, 256));
```

If the pixels aren't on the GPU yet, [`picture.h`](../examples/app/common/picture.h) can upload them too. The image and download examples use it.

- Once you no longer need a texture, call `ImGui_ImplDrako3d_RemoveTexture(id)` after the last frame that shows it. Keep its memory until the GPU has drawn that frame.
- There's space for 64 textures, including ImGui's fonts and removed textures that the GPU still uses. If you need more, set `MaxTextures` in `ImGui_ImplDrako3d_InitInfo`, otherwise the app aborts.

## Input

- ImGui uses the controller while `ImGuiConfigFlags_NavEnableGamepad` is set. Clear the flag while your app needs the controller itself.
- Touches and clicks on a window belong to ImGui, so ignore them in your app while `io.WantCaptureMouse` is true.
- Pressing + closes the app. To use + for something else, set `app.PlusCloses` to false.

## Notifications

Your app can show short messages at the top of the screen, with the same function as plugins:

```cpp
#include "nx2-imgui/notify.h"

Overlay_Notify({ .Title = "Download finished", .Text = "duck.png", .Type = OverlayNotification_Good });
```

[The plugin guide](plugins.md#notifications) explains the types and limits. The overlay draws the messages, so your users need `nx2-imgui.nso` 0.13.0 or later in `/kaihen/plugins`, and have to start the app from hbmenu. Otherwise `Overlay_Notify` returns an error, and the rest of your app works as usual.

All apps in this repository can already call it. To add it to your own:

1. Copy `include/`, `src/common/` and `src/app/`, and keep their folder structure.
2. Compile `src/app/link.cpp`, `src/common/link.cpp` and `src/common/notify.cpp` with `include/` on the include path. You don't need the other files in `src/common/`, but keep the headers.
3. Install [libkaihen](https://github.com/ouncebrew/kaihen/tree/1.0.0/libkaihen). Only its headers are needed, so there's nothing to link.

## Closing

When someone presses +, `BeginFrame()` returns false and the loop ends. Clean up after the loop, as in the [download example](../examples/app/download/main.cpp):

```cpp
worker.join();   // your own thread, after you told it to stop
socketExit();    // if you called socketInitializeDefault()
app.Destroy();   // waits for the GPU, then shuts down ImGui
return 0;
```

- If you have a `std::thread`, call `join()` before it's destroyed, otherwise the app crashes.
- Free textures and other GPU memory after `app.Destroy()`. drako3d's `Unique` types do that by themselves if you declare them after `app`.
- Call the exit function of each service you initialized. Handles that you leave open, like events, stay open in hbmenu.
- Closing the app from the HOME menu skips all of this. To prevent that, call `appletLockExit()` at the start and `appletUnlockExit()` at the end. You then have 15 seconds to clean up.

## Limits

- `DisplaySize` is always 1280x720. `DisplayFramebufferScale` follows the resolution of the window.
- `ImGui_ImplDrako3d_RenderDrawData` waits for the fence of an earlier frame. Submit, and then present or flush, before you call it again, otherwise it hangs.
- Render to a `_Unorm` format. Colors are wrong in sRGB and HDR formats.
- The software keyboard doesn't open for text longer than 500 characters.
- USB keyboards and mice don't work. The mouse is always a Joy-Con 2.
