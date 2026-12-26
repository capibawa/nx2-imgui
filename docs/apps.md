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

[`make`](../README.md#building) builds these [examples](../examples/README.md#apps):

| Example | What it shows |
|---|---|
| [`demo`](../examples/app/demo/main.cpp) | The Dear ImGui demo |
| [`image`](../examples/app/image/main.cpp) | A picture from a PNG file |
| [`input`](../examples/app/input/main.cpp) | Sticks, buttons, motion, touch and mouse, shared with ImGui |
| [`scene`](../examples/app/scene/main.cpp) | A 3D cube below the windows, with its own shaders |
| [`sound`](../examples/app/sound/main.cpp) | Sound from a WAV file, with [`wav.h`](../examples/app/sound/wav.h) and [`player.h`](../examples/app/sound/player.h) to copy |
| [`folder-sizes`](../examples/app/folder-sizes/main.cpp) | Long work in a thread, with progress and a cancel button |
| [`file-picker`](../examples/app/file-picker/main.cpp) | A dialog to choose a file, in [one header](../examples/app/file-picker/file_picker.h) to copy |
| [`text-editor`](../examples/app/text-editor/main.cpp) | Editing a text file with the console's keyboard, and saving it safely with [one header](../examples/app/text-editor/text_file.h) to copy |
| [`download`](../examples/app/download/main.cpp) | A picture or a text from the internet, over HTTPS |

All but the demo use [`theme.h`](../include/nx2-imgui/theme.h), which has the colors and widgets of our plugins.

## An app you already have

1. Add `imgui_impl_drako3d` and `imgui_impl_ounce` from `backends/`, and Dear ImGui 1.93.1 or later.
2. Compile with `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS`, and link `-ldrako3d -lnx`.
3. Copy the setup and the frame loop from `app.h`, `fonts.h` and `swapchain.h`.

## Drawing below the windows

Draw your own content before you call `ImGui_ImplDrako3d_RenderDrawData`. It changes the shaders, buffers, states, viewport and scissor, so set yours again in each frame, like `app.h` and the scene example.

## Your own textures

Register the texture's `dk::ImageView` to get an ID for `ImGui::Image`:

```cpp
const dk::ImageView view{image};
ImTextureID id = ImGui_ImplDrako3d_AddTexture(&view);
ImGui::Image(id, ImVec2(256, 256));
```

[`picture.h`](../examples/app/common/picture.h) also copies the pixels to the GPU, for the image and download examples.

## Input

- ImGui uses the controller while `ImGuiConfigFlags_NavEnableGamepad` is set. Remove the flag while your app needs the controller.
- Touches and clicks on a window are for ImGui. Ignore them in your app while `io.WantCaptureMouse` is true.

## Closing

`BeginFrame()` returns false after you press +. Clean up after the loop, then return from `main` to go back to hbmenu:

```cpp
worker.join();   // your own thread, after you told it to stop
socketExit();    // if you called socketInitializeDefault()
app.Destroy();   // waits for the GPU, then shuts down ImGui
return 0;
```

- Stop threads first, because they can still use everything else. Destroying a `std::thread` without `join()` crashes the app.
- Free textures and other GPU memory after `app.Destroy()`. drako3d's `Unique` types do it by themselves if you declare them after `app`.
- Call the exit function of each service you initialized. libounce closes services and files that are still open, but not other handles, like events. Those stay open in hbmenu, which runs in the same process.
- Closing the software from the HOME menu skips all of this. To clean up there too, call `appletLockExit()` at the start and `appletUnlockExit()` at the end. `BeginFrame()` then returns false, and you have 15 seconds.

The [download example](../examples/app/download/main.cpp) has a thread, services and a picture to clean up.

## Limits

- `DisplaySize` is always 1280x720. `DisplayFramebufferScale` follows the resolution of the window.
- `ImGui_ImplDrako3d_RenderDrawData` waits for the fence of an earlier frame. Submit, then present or flush before you call it again, or it hangs.
- Render to a `_Unorm` format. sRGB and HDR formats show the wrong colors.
- The software keyboard doesn't open for text over 500 characters.
- USB keyboards and mice don't work.
