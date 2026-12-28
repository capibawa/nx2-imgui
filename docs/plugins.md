# ImGui in a plugin

Shows Dear ImGui windows on top of games and the HOME menu. The plugin runs in its own process, and [`overlay.h`](../include/nx2-imgui/overlay.h) has all functions.

For windows inside of one game, [make a game mod](game-mods.md) instead.

## A new plugin

Copy the [starter](https://github.com/capibawa/nx2-imgui-starter), which builds without more setup. A small `plugin/main.cpp` looks like this:

```cpp
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"

static void DrawMenu()
{
    if (Theme::BeginWindow("My plugin"))
    {
        ImGui::Text("Hello");
        if (Theme::BackButton())
            Overlay_GoBack();
    }
    Theme::EndWindow();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "my-plugin";
    info.Title = "My plugin";
    info.OnDrawMenu = DrawMenu;
    info.Version = "1.0.0";
    info.Author = "you";
    info.Repository = "github.com/you/my-plugin";
    return Overlay_Run(info);
}
```

The window and the button are from the [overlay theme](theme.md), which has the look and the controls of our own plugins. ImGui's functions work too.

Users need nx2-imgui too, in the version that you built your plugin with or a newer one. When you release your plugin:

- Link to [our latest release](https://github.com/capibawa/nx2-imgui/releases/latest), and say which version your plugin needs.
- Don't include `nx2-imgui.nso`. All plugins share it, so your copy could replace a newer one that another plugin needs.

[`make`](../README.md#building) also builds the [example plugins](../examples/README.md#plugins).

## A plugin you already have

1. Copy `include/`, `src/common/` and `src/plugin/`, and keep their folder structure. Add Dear ImGui 1.93.1 or later.
2. Put `include/` and Dear ImGui on the include path.
3. Compile all of it, Dear ImGui too, with `-std=gnu++20 -DIMGUI_USER_CONFIG='"nx2-imgui/imgui_config.h"'`.
4. Link `-lkaihen_plugin -lounce_core`.
5. Remove your own `__appInit`, `__appExit`, `__nx_applet_type` and `pluginRuntimeInitialize`, if you have them. `Overlay_Run` does that part, and runs until `Overlay_Stop`.

## In your code

You only need to set the functions in `OverlayInfo` that you use:

| Function | When it's called |
|---|---|
| `OnStart` | Once, before the other functions. If nothing is shown by then, 30 seconds after the plugin started. |
| `OnOpenMenu` | Each time the menu opens, before the first `OnDrawMenu`. |
| `OnDrawMenu` | For each frame while the menu is open. |
| `OnCloseMenu` | Each time after the menu was closed, for example to save what changed. |
| `OnDrawHud` | Every `HudIntervalMs`, 500 by default and from 33 to 1000, and for each frame while the menu is open. |
| `OnDescribe`, `OnGetDot` | While the list of plugins is open, once a second or with each `OnDrawHud`. |
| `OnStop` | Before the plugin stops or restarts, to undo changes in the running game. It has 5 seconds, and isn't called after a crash or a forced stop. |

- Load settings and start threads in `OnStart`, not in `main`, because the console may still be starting then. `OnStop` can be called without `OnStart` before it.
- `OnDrawMenu` and `OnDrawHud` can run twice for one frame, for example when a window changes its size. Do things that should only happen once in the other functions.
- `OnDrawHud` draws windows that stay on screen in games, like the clock. Set `HudOutsideGames` to show them everywhere. Use [`Theme::BeginHud`](theme.md#on-screen-during-a-game) or `ImGuiWindowFlags_NoFocusOnAppearing`, or they take the focus from the menu.
- `Overlay_CloseMenu` closes the menu. `Overlay_GoBack` shows the list of plugins again if the menu was opened from there, and closes it otherwise. Call it on the first page of your menu when [B is pressed](theme.md#buttons), like our own plugins do. `Overlay_Stop` ends the plugin. If the menu is open when kaiHEN stops the plugin, `OnCloseMenu` is only called if you also have an `OnStop`.
- `Overlay_GetStatus` says if the console is in handheld mode, which game is running, and if the menu is light. Only use it in these functions. For another thread, copy what it needs.
- [`game.h`](../include/nx2-imgui/game.h) reads and writes the code and data of the running game, but not its heap.
- To read controllers, call `hidInitialize` and `padConfigureInput(8, HidNpadStyleSet_NpadStandard | HidNpadStyleTag_NpadSystemExt)` from `OnStart`. kaiHEN and all plugins share this setting, so don't use less.
- For a button combination that works without the menu, read the controllers in a thread, like the [stopwatch](../examples/plugin/stopwatch/main.cpp). The game gets the buttons too.

### Name and version

`Name` is for the files of the plugin: the log, `/logs/<name>.log`, and the settings. `Title` is the name in the list of plugins, and `OnDescribe` returns a few words to show next to it, like `On`, or null. `OnGetDot` adds a dot and gives both its color: green for `OverlayDot_Good`, yellow for `OverlayDot_Busy` and red for `OverlayDot_Error`. Without it, or with `OverlayDot_None`, there is only gray text.

`Version`, `Author` and `Repository` are shown under "Plugin details" in the menu. Please set them, so that users know what they have and where to find updates. "View log" there opens the log.

`Name`, `Title`, `Author` and the text from `OnDescribe` can have up to 31 bytes, `Version` 15 and `Repository` 63. Longer ones are cut off. The strings in `OverlayInfo` aren't copied, so they have to stay valid while the plugin runs.

### Settings

`Overlay_LoadSettings` and `Overlay_SaveSettings` keep settings in `/config/<name>/config.ini`. If there's no file yet, you get an empty text.

If the file can't be read or is too long for your buffer, loading returns false. Saving fails too then, so that nothing in the file is lost. Show that in your menu, or users wonder where their changes went. [Saving](theme.md#saving) has an example.

## Limits

- `DisplaySize` is always 1280x720, and the overlay draws at 1920x1080.
- The game keeps running while the menu is open, but gets no input.
- Large areas that change in each frame are slow, because the CPU draws them.
- Only ImGui's own font textures work. Draw callbacks are ignored.
- The vertices, indices and new glyphs of a frame have to fit into 2 MB.
- The heap starts with 2 MB and grows up to 6 MB. The draw data is in there too. Define `__nx_heap_size` for another maximum, as a multiple of 2 MB.
- Text fields open a keyboard with ASCII characters and accented Latin letters. Hold a letter to see its accents. The keyboard also shows the field's label, even one that is hidden with `##`. It doesn't open for `InputTextMultiline`.
- Number fields open a number pad instead, and what you type replaces the old number. Set `ImGuiInputTextFlags_CharsHexadecimal` for hexadecimal ones, so that the pad has A to F. `InputText` gets the pad with this flag, `CharsDecimal` or `CharsScientific`, and only replaces the old text with `AutoSelectAll`.
- Screenshots don't include the overlay.
