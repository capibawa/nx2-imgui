# ImGui inside of a game

Shows Dear ImGui windows from a LayeredFS mod, for example to debug it. The mod runs in the game's process, so your code can use the game's memory and functions directly.

This is experimental and was only tested in a few games.

For windows on top of every game, [make a plugin](plugins.md) instead. Both use the functions in [`overlay.h`](../include/nx2-imgui/overlay.h).

Press both sticks to open or close the menu, unless the mod [chooses other buttons](#in-your-code). The menu works with a controller, with the Joy-Con 2 as a mouse, and with the touch screen when the console isn't docked. The game keeps running, but gets no buttons, sticks, touches or mouse movement while the menu is open. Motion still reaches it.

## Installing the demo

Copy `mods/ImGui Demo` from the [latest release](https://github.com/capibawa/nx2-imgui/releases/latest) into `/kaihen/contents/<title id>/mods/`, turn it on in [the mods plugin](../plugins/mods/README.md) and restart the game. Without that plugin, copy the demo's `subsdk9` into `/kaihen/contents/<title id>/exefs/` instead.

## How it works

`Overlay_Run` replaces the game's GOT entries for functions like `nvnBootstrapLoader` and `nn::hid::GetNpadStates`. It doesn't patch code, only [`Hooks_Install`](#replacing-the-games-functions) does. Before each `nvnQueuePresentTexture`, it draws the windows into the game's texture with an NVN queue of its own, so the state of the game's queue stays as it is.

In a game that doesn't use touch or the mouse, the mod turns them on when the menu opens for the first time.

## A new mod

Copy the [starter](https://github.com/capibawa/nx2-imgui-starter), which builds without more setup. A small `mod/main.cpp` looks like this:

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

`main` runs from the module's init function, before the game's own.

A game loads `subsdk0` to `subsdk9`, and may have some of its own. If another mod already uses `subsdk9`, rename yours to a free one. The cheat helper uses `subsdk8` if it's free.

[`make mods`](../README.md#building) builds these [examples](../examples/README.md#game-mods):

| File | What it shows |
|---|---|
| [`mod-demo.nso`](../examples/plugin/demo/main.cpp) | The Dear ImGui demo, from the same code as the plugin |
| [`mod-log.nso`](../examples/mod/log/main.cpp) | The log window, with how long the game takes to open its files |
| [`mod-live-values.nso`](../examples/mod/live-values/main.cpp) | Values in the game's memory, by their offset from `main` |
| [`mod-frame-times.nso`](../examples/mod/frame-times/main.cpp) | A graph of how long each frame takes |
| [`mod-game-speed.nso`](../examples/mod/game-speed/main.cpp) | A slider for the game's speed, which replaces the SDK's and NVN's clocks |
| [`mod-function-calls.nso`](../examples/mod/function-calls/main.cpp) | How often the game calls a function, and what calls it |
| [`mod-textures.nso`](../examples/mod/textures/main.cpp) | The game's textures, with a list to choose from |
| [`mod-notes.nso`](../examples/mod/notes/main.cpp) | Notes for each game, saved on the SD card |
| [`mod-memory-viewer.nso`](../examples/mod/memory-viewer/main.cpp) | The memory viewer below, opened at a struct of the mod |
| [`mod-vignette.nso`](../examples/mod/vignette/main.cpp) | Darkens the edges of the game's picture with its own shaders |

## Replacing the game's functions

`Hooks_Install` from [`nx2-imgui/hooks.h`](../include/nx2-imgui/hooks.h) replaces functions of the game itself:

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

- `Code_Find` looks for a function by its first instructions, up to 128 bytes. Use `??` for addresses, which change with most updates of the game: the first three bytes of `bl`, all of `adrp`, and the middle two of the `add` or `ldr` after it. The bytes have to be in exactly one place.
- `Code_At(0x123450, 0xA9BE7BFD)` takes the offset from `main` instead, and the instruction that has to be there. After an update, the offset has to be found again.
- If a function isn't found, `Hooks_Install` replaces none of them, and `Mod_GetLog()` says why.
- Call `Hooks_Install` in `main`, when the game doesn't use its functions yet. In `OnDrawMenu`, call it before ImGui's functions.
- The game calls the replacement on any of its threads, also on several at once.
- kaiHEN 20261201 or later writes the change into the game's code. Functions that start with `bl`, `adr` or a load relative to the PC can't be replaced, and those that jump back to their first instruction would call the replacement again each time.
- For functions that the game imports from the SDK, like `nn::fs::OpenFile` in the log example, `Links_Replace` from [`nx2-imgui/links.h`](../include/nx2-imgui/links.h) does it without changing code.

## A mod you already have

1. Copy these, and keep their folder structure: `include/`, `src/common/`, `src/mod/`, and `imgui_impl_nvn.cpp`, `imgui_impl_nvn.h`, `imgui_impl_nvn_shaders.h`, `imgui_impl_drako3d_shaders.h` and `nvn.h` from `backends/`. Add Dear ImGui 1.93.1 or later.
2. Put `include/`, Dear ImGui and [libkaihen's headers](https://github.com/ouncebrew/kaihen/tree/main/libkaihen/include) on the include path. If your framework has hooks of its own, you can leave out `src/mod/hooks.cpp`.
3. Compile all of it, Dear ImGui too, as C++20 or later with `-DIMGUI_USER_CONFIG='"nx2-imgui/mod_config.h"' -ffixed-x18 -fno-threadsafe-statics`.
4. Call `Overlay_Run` in your mod's init code. It sets up the hooks and the log, and returns.

ImGui needs a heap of 4 MB:

- **exlaunch:** copy the folders right into `source/`, then `include/` is on the include path. Set `HeapSize` in `setting.hpp` to `0x400000`, and include `lib.hpp` before the headers of nx2-imgui.
- **LibHakkun:** use the `ExpHeap` and `HeapSourceBss` addons with `HAKKUN_BSS_HEAP_SIZE 0x400000`. You also need libounce's headers, a `sys/lock.h` with newlib's lock types, and `svcQueryMemory`, `svcCloseHandle`, `svcSendSyncRequest`, `svcGetInfo`, `svcSleepThread`, `svcCreateThread`, `svcStartThread` and `svcSetThreadCoreMask` that call the same ones in `hk::svc`, like `hk::svc::QueryMemory`.

## In your code

- `OnDrawMenu` and `OnDrawHud` run on the thread that presents the game's frames, with a 64 KB stack. `OnDrawHud` is called every `HudIntervalMs`, 500 by default, and for each frame while the menu is open.
- `MenuButtons` in `OverlayInfo` changes the buttons that open and close the menu, for example `.MenuButtons = HidNpadButton_L | HidNpadButton_StickR`. The game still gets them until all of them are down.
- `DisplaySize` is always 1280x720.
- Call the game's functions before ImGui's. newlib's `printf` changes x18, which games may use.
- Text can use the console's shared fonts, as in plugins: more alphabets, Japanese, Chinese, Korean and button icons, such as `\uE0E0` for A. They come from the game's `nn::pl`. If that isn't possible, there's only ImGui's font, and `Mod_GetLog()` says why.
- `ImGui::Image` takes the game's textures as an `NvnTexture*`. If one looks empty, its alpha may not be meant for blending, so use `Mod_WithoutAlpha(texture)` from [`nx2-imgui/mod.h`](../include/nx2-imgui/mod.h). The game has to keep the texture until its next frame, and the texture's memory until the GPU has drawn that, which can be a few frames later. `OnDrawHud` is called for each frame while it shows one.
- The game crashes when you read an address that isn't mapped. Check it with `svcQueryMemory`, like the live values example.
- A mod can pause the game by not returning from its own `nvnQueuePresentTexture` until `Mod_NeedsPicture()` from [`nx2-imgui/mod.h`](../include/nx2-imgui/mod.h) is true. See [Game Speed](../examples/mod/game-speed/main.cpp).
- `Overlay_Log` works on any thread, also in hooks. It never waits for another thread, keeps the last 2048 lines and cuts them off after 239 bytes. Call `Mod_ShowLogWindow()` from [`nx2-imgui/mod.h`](../include/nx2-imgui/mod.h) in `OnDrawMenu` to show them in a window with a filter.
- If `OverlayInfo` has a `Name`, the log is also in `/logs/<name>.log`, as in plugins. Another thread writes it a moment later, so the last lines before a crash can be missing. The file has no size limit, so don't log thousands of lines per second.
- newlib has no locks here, so don't use `malloc` or `printf` on other threads.
- `Overlay_LoadSettings` and `Overlay_SaveSettings` keep settings in `/config/<name>/config.ini`, as in plugins. Set `Name` in `OverlayInfo`, and call them after `Overlay_Run`.
- For other files there are `Mod_ReadFile` and `Mod_AppendFile` in [`nx2-imgui/mod.h`](../include/nx2-imgui/mod.h), and `Overlay_ReplaceFile`. They need a `Name` too, or call `Overlay_OpenSdCard` first. `fopen` doesn't work. Games can't open the SD card, so this uses the access that kaiHEN gives to homebrew.
- Writing a file takes a moment. Do it when something changes, not in each frame.
- If nothing shows up, the log says why. If there's no log file, only `Mod_GetLog()` from `nx2-imgui/mod.h` does.

## Memory viewer

`MemoryViewer_Draw` from [`nx2-imgui/memory_viewer.h`](../include/nx2-imgui/memory_viewer.h) shows a window to browse and change the game's memory, including its heap:

```cpp
static void DrawMenu()
{
    MemoryViewer_Draw();
}
```

- `MemoryViewer_GoTo(address)` shows an address, for example of an object of the game.
- Choose a module or the heap at the top, and enter an offset from its start. "Address" takes an absolute address.
- L and R go to the page before and after.
- A changes a value. With the type "Pointer", A goes to where it points, and B goes back.
- To get to another window, hold Y and press L or R.

It checks each address before it reads or writes. The game can still crash if it unmaps the memory at that moment, or if it can't handle the new value.

## Your own shaders

Most games don't come with a shader compiler, so compile your shaders on the PC with [uam2](https://github.com/ouncebrew/uam2). [`nx2-imgui/nvn_shader.h`](../include/nx2-imgui/nvn_shader.h) loads its `.dksh` files into the game's NVN. It doesn't need the rest of nx2-imgui, so you can copy it into any mod that makes its own NVN calls, also one with LibHakkun.

In this repository, put `glow_vsh.glsl` and `glow_fsh.glsl` next to your mod's `main.cpp`. This compiles them into a `shaders.h`:

```sh
docker build -t nx2-imgui-shaders --target shaders .
docker run --rm -v "${PWD}:/work" nx2-imgui-shaders make shaders
```

Load each one into a memory pool for shader code, then create the program as usual:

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
- Your mod decides when and where to draw. The vignette example draws right before the ImGui windows, with an NVN queue of its own.

## Limits

- The game has to be a Switch 2 game that uses NVN.
- `ImGui::Image` can show 2D textures, and the first layer of arrays and cubemaps. Formats with integers aren't supported.
- As in plugins, draw callbacks are ignored, and the vertices, indices and new glyphs of a frame have to fit into about 3 MB.
- It takes about 12 MB of the game's memory.
