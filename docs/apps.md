# ImGui in an app

For homebrew apps that draw with [drako3d](https://github.com/ouncebrew/drako3d).

## A new app

Copy the [starter](https://github.com/capibawa/nx2-imgui-starter), which builds without more setup. A small `app/main.cpp` looks like this:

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

[`app.h`](../examples/app/common/app.h) has the setup and the frame loop. Files in the app's `romfs/` folder are at `romfs:/` after `romfsInit()`.

[`make`](../README.md#building) also builds the [example apps](../examples/README.md#apps). All but the demo use the [overlay theme and controls](theme.md).

## An app you already have

1. Add `imgui_impl_drako3d` and `imgui_impl_ounce` from `backends/`, and Dear ImGui 1.93.1 or later.
2. Compile with `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS`, and link `-ldrako3d -lnx`.
3. Copy the setup and the frame loop from [`app.h`](../examples/app/common/app.h), [`fonts.h`](../examples/app/common/fonts.h) and [`swapchain.h`](../examples/app/common/swapchain.h).

If you write your own frame loop:

- Call `ImGui_ImplOunce_Init` before `hidInitializeTouchScreen`, and `padUpdate` before `ImGui_ImplOunce_NewFrame`. Both backend functions return a `Result`, `NewFrame` for example if the keyboard couldn't open.
- Check the size of the window after `ImGui_ImplOunce_NewFrame`. The console can be docked or undocked while the keyboard is open, and the swapchain needs the new size then.

## Drawing below the windows

Pass a function to `app.EndFrame()`, like the [scene example](../examples/app/scene/main.cpp). It's called right before ImGui draws.

In your own loop, draw before you call `ImGui_ImplDrako3d_RenderDrawData`. It changes the shaders, buffers, states, viewport and scissor, so set yours again in each frame. If you have your own descriptor sets, they also need a barrier with `DkInvalidateFlags_Descriptors` before you bind them again.

## Your own textures

Register the texture's `dk::ImageView` once to get an ID for `ImGui::Image`:

```cpp
const dk::ImageView view{image};
ImTextureID id = ImGui_ImplDrako3d_AddTexture(&view);
ImGui::Image(id, ImVec2(256, 256));
```

[`picture.h`](../examples/app/common/picture.h) also copies the pixels to the GPU, for the image and download examples.

- After the last frame with the texture, call `ImGui_ImplDrako3d_RemoveTexture(id)`. Keep its memory until the GPU has drawn that frame.
- There's space for 64 textures, also counting ImGui's fonts and removed ones that the GPU still uses. If you need more, set `MaxTextures`, or the app aborts.

## Input

- ImGui uses the controller while `ImGuiConfigFlags_NavEnableGamepad` is set. Remove the flag while your app needs the controller.
- Touches and clicks on a window are for ImGui. Ignore them in your app while `io.WantCaptureMouse` is true.
- Pressing + closes the app. Set `app.PlusCloses` to false if you want to use it for something else.

## Closing

`BeginFrame()` returns false after you press +. Clean up after the loop, like the [download example](../examples/app/download/main.cpp) does:

```cpp
worker.join();   // your own thread, after you told it to stop
socketExit();    // if you called socketInitializeDefault()
app.Destroy();   // waits for the GPU, then shuts down ImGui
return 0;
```

- Destroying a `std::thread` without `join()` crashes the app.
- Free textures and other GPU memory after `app.Destroy()`. drako3d's `Unique` types do it by themselves if you declare them after `app`.
- Call the exit function of each service you initialized. Handles that you leave open, like events, stay open in hbmenu.
- Closing the software from the HOME menu skips all of this, unless you call `appletLockExit()` at the start and `appletUnlockExit()` at the end. You then have 15 seconds.

## Limits

- `DisplaySize` is always 1280x720. `DisplayFramebufferScale` follows the resolution of the window.
- `ImGui_ImplDrako3d_RenderDrawData` waits for the fence of an earlier frame. Submit, then present or flush before you call it again, or it hangs.
- Render to a `_Unorm` format. sRGB and HDR formats show the wrong colors.
- The software keyboard doesn't open for text over 500 characters.
- USB keyboards and mice don't work.
