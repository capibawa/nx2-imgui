# ImGui in a plugin

Shows Dear ImGui windows on top of games and the HOME menu. The plugin runs in its own process, and [`overlay.h`](../include/nx2-imgui/overlay.h) has all functions.

For windows inside of one game, [make a game mod](game-mods.md) instead.

## A new plugin

Copy the [starter](https://github.com/capibawa/nx2-imgui-starter), which builds without more setup. A small `plugin/main.cpp` looks like this:

```cpp
#include "imgui.h"
#include "nx2-imgui/overlay.h"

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
    info.OnDrawMenu = DrawMenu;
    return Overlay_Run(info);
}
```

Users need `nx2-imgui.nso` too.

[`make`](../README.md#building) builds these [examples](../examples/README.md#plugins):

| File | What it shows |
|---|---|
| [`nx2-imgui-demo.nso`](../examples/plugin/demo/main.cpp) | The Dear ImGui demo |
| [`nx2-imgui-clock.nso`](../examples/plugin/clock/main.cpp) | A clock that stays on screen, with a saved setting |
| [`nx2-imgui-controller-display.nso`](../examples/plugin/controller-display/main.cpp) | A controller on screen that shows the buttons and sticks in use |
| [`nx2-imgui-game-info.nso`](../examples/plugin/game-info/main.cpp) | The IDs, modules and memory of the running game |
| [`nx2-imgui-stopwatch.nso`](../examples/plugin/stopwatch/main.cpp) | A stopwatch that a button combination starts, stops and clears during a game |

## A plugin you already have

1. Copy `include/`, `src/common/` and `src/plugin/`, and keep their folder structure. Add Dear ImGui 1.93.1 or later.
2. Put `include/` and Dear ImGui on the include path.
3. Compile all of it, Dear ImGui too, with `-std=gnu++20 -DIMGUI_USER_CONFIG='"nx2-imgui/imgui_config.h"'`.
4. Link `-lkaihen_plugin -lounce_core`.
5. Remove your own `__appInit`, `__appExit`, `__nx_applet_type` and `pluginRuntimeInitialize`, if you have them. `Overlay_Run` does that part, and runs until `Overlay_Stop`.

## In your code

- `OnDrawHud` draws windows that stay on screen in games, like the clock. It's called every `HudIntervalMs`, 500 by default and at least 33, and for each frame while your menu is open. Set `HudOutsideGames` to show them everywhere. Use `ImGuiWindowFlags_NoFocusOnAppearing`, or they take the focus from the menu.
- `Overlay_LoadSettings` and `Overlay_SaveSettings` keep settings in `/config/<name>/config.ini`. Call them from one of the `On...` functions, not before `Overlay_Run`.
- A plugin can be stopped at any moment, so save settings when they change.
- `Title` is what the list of plugins shows, or `Name` without it. `OnDescribe` returns a few words for next to it, like `On`. It's called while the list is open, once a second or with each `OnDrawHud`.
- `OnStop` is called right before the plugin stops or restarts. Use it to undo what would stay otherwise, like changes in the running game. It should take less than 5 seconds, or kaiHEN reports that the plugin is still running. It isn't called after a crash or a forced stop, or when the console turns off.
- [`theme.h`](../include/nx2-imgui/theme.h) has the colors and widgets of our plugins.
- [`game.h`](../include/nx2-imgui/game.h) reads and writes the code and data of the running game, but not its heap.
- To read controllers, call `hidInitialize` and `padConfigureInput(8, HidNpadStyleSet_NpadStandard | HidNpadStyleTag_NpadSystemExt)` from `OnDrawMenu` or `OnDrawHud`. kaiHEN and all plugins share this setting, so don't use less.
- For a button combination that works without the menu, read the controllers in a thread, like the stopwatch. The game gets the buttons too.

## Limits

- `DisplaySize` is always 1280x720, and the overlay draws at 1920x1080.
- The game keeps running while the menu is open, but gets no input.
- With the Joy-Con 2 as a mouse, ZL or ZR is the left button, L or R the right one, and the stick scrolls. Plugins built with 0.9.1 or older have to be built again for it.
- Large areas that change in each frame are slow, because the CPU draws them.
- Only ImGui's own font textures work. Draw callbacks are ignored.
- The vertices, indices and new glyphs of a frame have to fit into 2 MB.
- The heap starts with 2 MB and grows up to 6 MB. The draw data is in there too. Define `__nx_heap_size` for another maximum, as a multiple of 2 MB.
- Text fields open a keyboard with ASCII characters and accented Latin letters. Hold a letter to see its accents. The keyboard also shows the field's label, even one that is hidden with `##`. It doesn't open for `InputTextMultiline`.
- Number fields open a number pad instead, and what you type replaces the old number. Set `ImGuiInputTextFlags_CharsHexadecimal` for hexadecimal ones, so that the pad has A to F. `InputText` gets the pad with this flag, `CharsDecimal` or `CharsScientific`, and only replaces the old text with `AutoSelectAll`.
- Screenshots don't include the overlay.
