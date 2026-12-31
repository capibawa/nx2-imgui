# ImGui inside a game

A LayeredFS mod can show Dear ImGui windows inside a game, for example to debug the mod itself. It runs in the game's process, so your code can use the game's memory and functions directly.

This is experimental and has only been tested in a few games. You need [kaiHEN 1.0.0](https://github.com/ouncebrew/kaihen/releases/latest) or later, and a Switch 2 game that uses NVN.

Start with [a new mod](#creating-a-mod), or add ImGui to [one you already have](#adding-to-an-existing-mod).

For windows on top of every game, [make a plugin](plugins.md) instead. Plugins and mods share the functions in [`overlay.h`](../include/nx2-imgui/overlay.h) and the [overlay theme and controls](theme.md).

Press both sticks to open or close the menu. You can use it with a controller, touch and the Joy-Con 2 as a mouse. While it's open, the game keeps running, but only gets motion input.

## Installing the demo

1. Copy `mods/ImGui Demo` from the [latest release](https://github.com/capibawa/nx2-imgui/releases/latest) into `/kaihen/contents/<title id>/mods/`.
2. Turn it on in [the mods plugin](../plugins/mods/README.md) and restart the game.

Without that plugin, copy the demo's `subsdk9` into `/kaihen/contents/<title id>/exefs/` instead, if that folder doesn't have one already.

## How it works

`Overlay_Run` replaces the game's GOT entries for functions like `nvnBootstrapLoader` and `nn::hid::GetNpadStates`. It doesn't patch any code. Only [`Hooks_Install`](#replacing-game-functions) does.

Before each `nvnQueuePresentTexture`, it draws the windows into the game's texture. It uses its own NVN queue for that, so the state of the game's queue doesn't change.

## Creating a mod

Copy the [starter](https://github.com/capibawa/nx2-imgui-starter), which is ready to build. A small `mod/main.cpp` looks like this:

```cpp
#include "imgui.h"
#include "nx2-imgui/overlay.h"

static void DrawMenu()
{
    ImGui::Begin("My mod");
    ImGui::Text("Hello");
    ImGui::End();
}

int main() { return Overlay_Run({ .OnDrawMenu = DrawMenu }); }
```

`main` runs from the module's init function, before the game's own `main`.

Also set a `Name` in `OverlayInfo`, like `.Name = "my-mod"`, to get a log at `/logs/my-mod.log`. If nothing shows up in the game, the log says why.

A game loads `subsdk0` to `subsdk9`, and may have some of its own. If another mod already uses `subsdk9`, rename yours to a free one. The helper of the [cheats plugin](../plugins/cheats/README.md) uses `subsdk8` if it's free.

[`make mods`](../README.md#building) builds the [example mods](../examples/README.md#game-mods).

### Packaging a mod

For [the mods plugin](../plugins/mods/README.md#adding-mods), put `exefs/` into a folder named after the mod. You can add a [`mod.ini`](../examples/plugin/demo/mod.ini) next to it, which the plugin shows under "Details". The format is the same as in [KaiMods](https://github.com/jasdhfafdsf-web/KaiMods):

```ini
version=1.0
author=Name
summary=What the mod does
```

You can also write `description` instead of `summary`, and `\n` starts a new line. Don't include `on.flag` or `moved.txt`, because the plugin creates them itself.

## Replacing game functions

`Hooks_Install` from [`nx2-imgui/hooks.h`](../include/nx2-imgui/hooks.h) replaces the game's own functions:

```cpp
static int GetDamage(void* player, int base);
static Hook g_Hooks[] = { { .Replacement = (void*)GetDamage } };

static int GetDamage(void* player, int base)
{
    return ((decltype(GetDamage)*)g_Hooks[0].Original)(player, base) * 2;
}

int main()
{
    g_Hooks[0].Function = Code_Find("FD 7B BE A9 F4 4F 01 A9 ?? ?? ?? 94");
    Hooks_Install(g_Hooks, 1);
    return Overlay_Run({ .OnDrawMenu = DrawMenu });
}
```

There are two ways to find a function:

- `Code_Find` looks for its first instructions, up to 128 bytes, which have to be in exactly one place. Addresses change with most game updates, so use `??` for them: the first three bytes of `bl`, all of `adrp`, and the middle two of the `add` or `ldr` after it.
- `Code_At(0x123450, 0xA9BE7BFD)` takes the offset from `main` instead, and the instruction that has to be there. After an update, you have to find the offset again.

If a function isn't found, `Hooks_Install` replaces none of them, and `Mod_GetLog()` says why.

When you replace functions:

- Call `Hooks_Install` in `main`, before the game uses its functions. If you call it in `OnDrawMenu`, do that before any ImGui function, [as with the game's own](#working-with-the-game).
- The game can call the replacement on any of its threads, and on several at once.
- kaiHEN writes the change into the game's code. Functions that start with `bl`, `adr` or a load relative to the PC can't be replaced. Functions that jump back to their first instruction would call the replacement again each time.
- If the game imports the function from the SDK, like `nn::fs::OpenFile` in the [log example](../examples/mod/log/main.cpp), use `Links_Replace` from [`nx2-imgui/links.h`](../include/nx2-imgui/links.h) instead. It doesn't change any code.

## Adding to an existing mod

1. Copy `include/`, `src/common/` and `src/mod/`, and these files from `backends/`: `imgui_impl_nvn.cpp`, `imgui_impl_nvn.h`, `imgui_impl_nvn_shaders.h`, `imgui_impl_drako3d_shaders.h` and `nvn.h`. Keep the folder structure. Add Dear ImGui 1.93.1 or later.
2. Put `include/`, Dear ImGui and [libkaihen's headers](https://github.com/ouncebrew/kaihen/tree/main/libkaihen/include) on the include path. If your framework has its own hooks, you can leave out `src/mod/hooks.cpp`.
3. Compile everything, including Dear ImGui, as C++20 or later with `-DIMGUI_USER_CONFIG='"nx2-imgui/mod_config.h"' -ffixed-x18 -fno-threadsafe-statics`.
4. Call `Overlay_Run` in your mod's init code. It sets up the hooks and the log, then returns. The strings in `OverlayInfo` aren't copied, so they have to stay valid.

ImGui needs a 4 MB heap. How you get one depends on your framework:

- **exlaunch:** copy the folders directly into `source/`, which puts `include/` on the include path. Set `HeapSize` in `setting.hpp` to `0x400000`, and include `lib.hpp` before nx2-imgui's headers.
- **LibHakkun:** use the `ExpHeap` and `HeapSourceBss` addons with `HAKKUN_BSS_HEAP_SIZE 0x400000`. You also need libounce's headers, a `sys/lock.h` with newlib's lock types, and `svcQueryMemory`, `svcCloseHandle`, `svcSendSyncRequest`, `svcGetInfo`, `svcSleepThread`, `svcCreateThread`, `svcStartThread` and `svcSetThreadCoreMask`, each calling its counterpart in `hk::svc`, like `hk::svc::QueryMemory`.

## Usage

### Menu

- `OnDrawMenu` and `OnDrawHud` run on the thread that presents the game's frames, with a 64 KB stack. `OnDrawHud` is called every `HudIntervalMs`, 500 by default, and for each frame while the menu is open.
- To open the menu with other buttons, set `MenuButtons` in `OverlayInfo`, like `.MenuButtons = HidNpadButton_L | HidNpadButton_StickR`. `Overlay_CloseMenu` closes it from your code, and `OnCloseMenu` is called each time it has closed.
- `DisplaySize` is always 1280x720.
- Text can use the console's shared fonts, as in plugins. They add more alphabets, Japanese, Chinese, Korean and button icons, such as `\uE0E0` for A. They come from the game's `nn::pl`. If that isn't possible, you only get ImGui's font, and `Mod_GetLog()` says why.
- `ImGui::Image` takes the game's textures as an `NvnTexture*`. The game has to keep the texture until its next frame, and the texture's memory until the GPU has drawn that frame, which can be a few frames later. `OnDrawHud` is called for each frame while it shows one.
- If a texture looks empty, its alpha may not be meant for blending. In that case, use `Mod_WithoutAlpha(texture)` from [`nx2-imgui/mod.h`](../include/nx2-imgui/mod.h).

### Working with the game

- Call the game's functions before ImGui's, because newlib's `printf` changes x18, which games may use.
- Reading an address that isn't mapped crashes the game. Check it with `svcQueryMemory` first, as the [live values example](../examples/mod/live-values/main.cpp) does.
- newlib has no locks here, so don't use `malloc` or `printf` on other threads. The functions you replace can run on those too.
- To pause the game, replace `nvnQueuePresentTexture` and don't return from yours until `Mod_NeedsPicture()` from [`nx2-imgui/mod.h`](../include/nx2-imgui/mod.h) is true. The game also has to continue when someone closes it from the HOME menu, otherwise the console ends it with an error after 15 seconds. [Game Tuner's module](../plugins/game-tuner/module/main.cpp) shows how to detect that.

### Logging

If nothing shows up in the game, the log says why.

- `Overlay_Log` works on any thread, including in hooks, and never waits for another one. It keeps the last 2048 lines and cuts each one off after 239 bytes.
- To see the log in a window with a filter, call `Mod_ShowLogWindow()` from [`nx2-imgui/mod.h`](../include/nx2-imgui/mod.h) in `OnDrawMenu`.
- If `OverlayInfo` has a `Name`, the log is also in `/logs/<name>.log`, as in plugins. Another thread writes it a moment later, so the last lines before a crash can be missing. The file has no size limit, so don't log thousands of lines per second.
- If nothing shows up and there's no log file either, only `Mod_GetLog()` from `nx2-imgui/mod.h` says why.

### Notifications

`Overlay_Notify` shows a short message at the top of the screen, even while your menu is closed:

```cpp
#include "nx2-imgui/notify.h"

Overlay_Notify({ .Title = "Item found", .Text = "Lantern" });
```

It's the same function as in plugins, and [their guide](plugins.md#notifications) explains the types and limits. In a mod, a few more things matter:

- The overlay draws the message, not your mod, so your users need `nx2-imgui.nso` 0.13.0 or later in `/kaihen/plugins`. Without it, `Overlay_Notify` returns an error, and the rest of your mod still works.
- Call it on the game's own threads, for example in `OnDrawMenu` or in a function you replaced. It doesn't work on threads you created with `svcCreateThread`.
- It opens a new connection each time, so call it when something happens and not in every frame.

### Settings and files

- `Overlay_LoadSettings` and `Overlay_SaveSettings` keep settings in `/config/<name>/config.ini`, [as in plugins](plugins.md#settings). Set `Name` in `OverlayInfo`, and call them after `Overlay_Run`, which returns right away in a mod.
- For other files, use `Mod_ReadFile` and `Mod_AppendFile` from [`nx2-imgui/mod.h`](../include/nx2-imgui/mod.h), and `Overlay_ReplaceFile`. They need a `Name` too. Without one, call `Overlay_OpenSdCard` first.
- `fopen` doesn't work. Games can't open the SD card themselves, so the functions above use the access that kaiHEN gives to homebrew.
- Writing a file takes a moment, so do it when something changes and not in every frame.

## Memory viewer

`MemoryViewer_Draw` from [`nx2-imgui/memory_viewer.h`](../include/nx2-imgui/memory_viewer.h) shows a window for browsing and changing the game's memory, including its heap:

```cpp
static void DrawMenu()
{
    MemoryViewer_Draw();
}
```

- Choose a module or the heap at the top, and enter an offset from its start. For an absolute address, choose "Address".
- To show an address from your code, such as that of an object in the game, call `MemoryViewer_GoTo(address)`.
- L and R go to the previous and next page.
- A changes a value. With the type "Pointer", A follows the pointer and B goes back.
- To get to another window, hold Y and press L or R.

It checks each address before it reads or writes. The game can still crash if it unmaps the memory at that moment, or can't handle the new value.

## Custom shaders

Most games don't include a shader compiler, so you compile your shaders on the PC with [uam2](https://github.com/ouncebrew/uam2). [`nx2-imgui/nvn_shader.h`](../include/nx2-imgui/nvn_shader.h) then loads the `.dksh` files into the game's NVN. The header doesn't need the rest of nx2-imgui, so you can copy it into any mod that makes its own NVN calls, including one with LibHakkun.

In this repository, put `glow_vsh.glsl` and `glow_fsh.glsl` next to your mod's `main.cpp`, and compile them into a `shaders.h`:

```sh
docker build -t nx2-imgui-shaders --target shaders .
docker run --rm -v "${PWD}:/work" nx2-imgui-shaders make shaders
```

Load each shader into a memory pool for shader code, then create the program as usual:

```cpp
#include "nx2-imgui/nvn_shader.h"
#include "shaders.h"

NvnShaderControl control;
if (const char* error = LoadNvnShader(&control, memory, glow_fsh_dksh))
    Overlay_Log("%s", error);
// nvnProgramSetShaders takes the GPU address of the memory, and &control
```

- A `binding` in GLSL is the index in `nvnCommandBufferBindTexture` and `nvnCommandBufferBindUniformBuffer`.
- Only vertex and fragment shaders work, without `gl_FragDepth`, `early_fragment_tests` and `post_depth_coverage`.
- If `control.ScratchSize` isn't 0, the shader also needs `nvnCommandBufferSetShaderScratchMemory`.
- Your mod decides when and where to draw. The [vignette example](../examples/mod/vignette/main.cpp) draws right before the ImGui windows, with its own NVN queue.

## Limits

- `ImGui::Image` can show 2D textures, and the first layer of arrays and cubemaps. Integer formats aren't supported.
- As in plugins, draw callbacks are ignored. The vertices, indices and new glyphs of a frame have to fit into about 3 MB.
- nx2-imgui takes about 12 MB of the game's memory.
