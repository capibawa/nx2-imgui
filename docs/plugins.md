# ImGui in a plugin

A [kaiHEN](https://github.com/ouncebrew/kaihen) plugin can show Dear ImGui windows on top of games and the HOME menu. It runs in its own process. The functions for that are in [`overlay.h`](../include/nx2-imgui/overlay.h).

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

The window and the button are from the [overlay theme](theme.md), so your plugin looks and works like ours. You can use ImGui's own functions too.

To try it, you need [nx2-imgui](../README.md#installing) on the console, in the version that you built your plugin with or a newer one. The starter's README explains how to build and install both.

[`make`](../README.md#building) also builds the [example plugins](../examples/README.md#plugins).

### Releasing it

Your users need nx2-imgui too, so when you release your plugin:

- Link to [our latest release](https://github.com/capibawa/nx2-imgui/releases/latest), and say which version your plugin needs.
- Don't include `nx2-imgui.nso`. All plugins share it, so your copy could replace a newer one that another plugin needs.

## A plugin you already have

1. Copy `include/`, `src/common/` and `src/plugin/` from this repository, and keep their folder structure. Add Dear ImGui 1.93.1 or later.
2. Put `include/` and Dear ImGui on the include path.
3. Compile all of it, Dear ImGui too, with `-std=gnu++20 -DIMGUI_USER_CONFIG='"nx2-imgui/imgui_config.h"'`.
4. Link `-lkaihen_plugin -lounce_core`. You need [libkaihen 1.0.0](https://github.com/ouncebrew/kaihen/tree/1.0.0/libkaihen) or later for this. If you can't find a package of it, run `make install` in that folder to build it yourself.
5. If you have your own `__appInit`, `__appExit`, `__nx_applet_type` or `pluginRuntimeInitialize`, remove them. `Overlay_Run` does that part, and runs until `Overlay_Stop`.

## In your code

You only need to set the functions in `OverlayInfo` that you use:

| Function | When it's called |
|---|---|
| `OnStart` | Once, before the other functions. If nothing of the plugin is shown in its first 30 seconds, it's called then. |
| `OnOpenMenu` | Each time the menu opens, before the first `OnDrawMenu`. |
| `OnDrawMenu` | For each frame while the menu is open. |
| `OnCloseMenu` | Each time after the menu was closed, for example to save what changed. |
| `OnDrawHud` | Every `HudIntervalMs`, 500 by default and from 33 to 1000, and for each frame while the menu is open. |
| `OnDescribe`, `OnGetDot` | While the list of plugins is open, once a second or with each `OnDrawHud`. |
| `OnStop` | Before the plugin stops or restarts, to undo changes in the running game. It has 5 seconds, and isn't called after a crash or a forced stop. |

Starting and drawing:

- Load settings and start threads in `OnStart`, not in `main`, because the console may still be starting then. `OnStop` can be called without `OnStart` before it.
- `OnDrawMenu` and `OnDrawHud` can run twice for one frame, for example when a window changes its size. If something should only happen once, do it in one of the other functions.
- `OnDrawHud` draws windows that stay on screen in games, like the clock. To show them everywhere, set `HudOutsideGames`. Use [`Theme::BeginHud`](theme.md#on-screen-during-a-game) or `ImGuiWindowFlags_NoFocusOnAppearing` for them, or they take the focus from the menu.

Closing the menu:

- `Overlay_CloseMenu` closes the menu.
- `Overlay_GoBack` shows the list of plugins again if the menu was opened from there, and closes it otherwise. Call it on the first page of your menu when [B is pressed](theme.md#buttons), like our own plugins do.
- `Overlay_Stop` ends the plugin.
- If you save something in `OnCloseMenu`, set an `OnStop` too. Without one, `OnCloseMenu` isn't called when kaiHEN stops the plugin while the menu is open.

The game and the controllers:

- `Overlay_GetStatus` says if the console is in handheld mode, which game is running, and if the menu has the light theme. Only call it in the functions of `OverlayInfo`. If another thread needs any of this, copy it in one of them.
- [`game.h`](../include/nx2-imgui/game.h) reads and writes the code and data of the running game, but not its heap. For more than that, you need [code in the game](#code-in-the-game).
- To read controllers, call `hidInitialize` and `padConfigureInput(8, HidNpadStyleSet_NpadStandard | HidNpadStyleTag_NpadSystemExt)` from `OnStart`. kaiHEN and all plugins share this setting, so don't use less.
- If you want a button combination that works without the menu, read the controllers in a thread, like the [stopwatch](../examples/plugin/stopwatch/main.cpp). The game gets the buttons too.

### Code in the game

Your plugin runs in its own process. From there it can read and write a game's code and data, but it can't reach the game's heap, or run code of your own in the game. For that you need a module, a small file that gets loaded into the game. It does the work there, while your plugin has the menu and tells it what to do. [Game Tuner](../plugins/game-tuner) is made like this, and so are our cheats and FPS plugins.

You can get the module into a game in two ways. If your users have kaiHEN 1.0.0 or later, use the first one, because then they don't have to install anything into their games:

- **kaiHEN adds it.** Call `GameModules_Add` from [`game_modules.h`](../src/plugin/game_modules.h) with a folder on the SD card. Each game that starts from then on gets `core.nso` from it, and the modules in `plugins/<title id>` are only for that game. kaiHEN's docs have [the details](https://github.com/ouncebrew/kaihen/blob/main/attach/README.md#plugins-modules-for-games). When your plugin ends, kaiHEN stops adding them, but games that are open keep theirs. It only takes four folders from all plugins together, so put all your modules in one.
- **As a mod**, an exefs module in the game's folder, like [other game mods](game-mods.md).

#### In the module

Your plugin doesn't know where the module is in the game's memory. So put a struct at the start of the module's data, with a number that the plugin can search for:

```cpp
// in a header for both
static constexpr u64 MyMagic = 0x314B4E494C594D58; // any number that nobody else uses
static constexpr u32 MyVersion = 1;

struct MyLink
{
    u64 Magic;
    u32 Version;
    u32 Speed; // in percent, from the plugin
};
```

This module slows down the clock that the game gets from the SDK:

```cpp
#include "nx2-imgui/links.h"

__attribute__((section(".data.link"), used, aligned(64)))
static MyLink g_Link = { .Magic = MyMagic, .Version = MyVersion, .Speed = 100 };

static u64 GetTick();
static Link g_Tick = { "_ZN2nn2os13GetSystemTickEv", (void*)GetTick, nullptr };

// the game calls this instead of nn::os::GetSystemTick. to keep it short, the time jumps when the speed changes
static u64 GetTick()
{
    const u64 real = ((u64 (*)())g_Tick.Original)();
    return real / 100 * __atomic_load_n(&g_Link.Speed, __ATOMIC_RELAXED);
}

// runs before the game's main
extern "C" void MyInit() { Links_Replace(&g_Tick, 1, false); }
```

The module has no heap, and nothing calls its constructors. [Replacing the game's functions](game-mods.md#replacing-the-games-functions) says how to find other functions. For a whole module, look at [Game Tuner's](../plugins/game-tuner/module/main.cpp), and at the [Makefile](../Makefile) for how to build it. The linker needs `-init=MyInit` and our [`module.ld`](../src/startup/module.ld), which puts `.data.link` at the start of the data. That's where the plugin looks for it.

#### In the plugin

With [`game.h`](../include/nx2-imgui/game.h), the plugin finds the struct and writes to it:

```cpp
static u64 g_Pid, g_Address, g_FindAt;

// false if the module isn't in the game, or not yet
static bool SetSpeed(u32 speed)
{
    const u64 pid = Overlay_GetStatus().GamePid, now = armGetSystemTick();
    if (pid != g_Pid)
        g_Address = g_FindAt = 0; // another game
    g_Pid = pid;
    if (pid == 0 || (g_Address == 0 && now < g_FindAt))
        return false;
    Game game;
    if (R_FAILED(game.Open(pid)))
        return false;
    if (g_Address == 0)
    {
        g_Address = game.Find(MyMagic);
        g_FindAt = now + 2 * armGetSystemTickFreq(); // it's slow, so don't search all the time
    }
    u32 version;
    const bool ok = g_Address != 0 && game.Read(g_Address + offsetof(MyLink, Version), &version, sizeof(version)) && version == MyVersion &&
        game.Write(g_Address + offsetof(MyLink, Speed), &speed, sizeof(speed));
    game.Close();
    game.Disconnect(); // kaiHEN only has four connections for all plugins
    return ok;
}
```

Never keep the game open for longer than that. If someone closes the game while your plugin still has it open, the console can freeze.

Change `MyVersion` each time you change the struct. When someone updates your plugin while a game is open, that game still has the old module.

The game goes on running while you write. That's fine for a single `u32` if the module reads it like above. If several values belong together, add a counter that is odd while you write them, like the [cheats plugin](../plugins/cheats/cheat_link.h) does.

Your changes stay in the game when your plugin ends, so undo them in `OnStop`. That isn't called after a crash, so when your plugin starts, read the struct to see what the game still has.

If your module makes the game wait, for example to pause it, it has to let go when someone closes the game. [Game mods](game-mods.md#the-game) says more about that.

### Name and version

`Name` is for the plugin's files: its settings, and its log at `/logs/<name>.log`. `Title` is what users see in the list of plugins. Next to it, you can show a few words that `OnDescribe` returns, like `On`. It can also return null.

`OnGetDot` adds a dot next to those words, and sets the color of both: green for `OverlayDot_Good`, yellow for `OverlayDot_Busy` and red for `OverlayDot_Error`. Without it, or with `OverlayDot_None`, there is only gray text. It needs an `OnDescribe`.

Please set `Version`, `Author` and `Repository` too. The menu shows them under "Plugin details", so users know what they have and where to find updates. "View log" there opens the log.

`Name`, `Title`, `Author` and the text from `OnDescribe` can have up to 31 bytes, `Version` 15 and `Repository` 63. Longer ones are cut off. The strings in `OverlayInfo` aren't copied, so they have to stay valid while the plugin runs.

### Settings

`Overlay_LoadSettings` and `Overlay_SaveSettings` keep settings in `/config/<name>/config.ini`. If there's no file yet, you get an empty text.

If the file can't be read or is too long for your buffer, loading returns false. Saving fails too after that, so that nothing in the file is lost. Tell the user about it in your menu, or they wonder where their changes went. [Saving](theme.md#saving) has an example.

### Images

`Overlay_CreateImage` takes pixels with red, green, blue and alpha, 8 bits each. It copies them and returns an image for `ImGui::Image`:

```cpp
static ImTextureData* g_Icon;

static void OpenMenu() { g_Icon = Overlay_CreateImage(pixels, 192, 192); }
static void CloseMenu() { Overlay_DestroyImage(g_Icon); g_Icon = nullptr; }

// in DrawMenu
if (g_Icon != nullptr)
    ImGui::Image(g_Icon->GetTexRef(), ImVec2(128, 128));
```

To read PNG or JPEG files, use [stb_image](https://github.com/nothings/stb/blob/master/stb_image.h), like the [image example](../examples/plugin/image/main.cpp).

How large they can be:

- An image can have up to 512x512 pixels, or as many in another shape with up to 1024 on a side. A plugin can have 32 images, with 2 MB all together. If there's no space for one, `Overlay_CreateImage` returns null and the log says why.
- The plugin keeps a copy too, so images also count for its heap. Destroy those you don't need, for example in `OnCloseMenu`.
- If the overlay itself has no memory for an image, it isn't shown until there is some, and `/logs/nx2-imgui.log` says so.

How they look:

- For the sharpest result, use 1.5 times the size on screen, like 192 pixels for 128. ImGui's screen has 1280x720, but the overlay draws at 1920x1080. Images that are shown at less than half of their size look rough.
- New images are sent in pieces of 64 KB or more per frame, and appear once they're complete. 512x512 pixels take a fraction of a second.
- To change an image, create a new one and destroy the old one. Don't do that in each `OnDrawMenu`, or large ones are never complete.
- Images don't repeat. With `uv` outside of 0 to 1, the pixels at the edges are stretched instead. Values past 4 disconnect the plugin from the overlay.

### Notifications

`Overlay_Notify` from [`notify.h`](../include/nx2-imgui/notify.h) shows a short message at the top of the screen, over games and the HOME menu. Use it for things that happen while your menu is closed:

```cpp
#include "nx2-imgui/notify.h"

Overlay_Notify({ .Title = "Download finished", .Text = "duck.png", .Type = OverlayNotification_Good });
```

Only the title is required. The type decides which icon is next to it: a blue i for `OverlayNotification_Info`, a green check mark for `Good`, a yellow exclamation mark for `Warning` or a red cross for `Error`. A message stays for 4 seconds, and an error for 8. If you need more or less, set `DurationMs`, up to 30 seconds.

- You can call it from any thread, and your plugin doesn't need an `OnDrawHud` for it.
- It returns as soon as nx2-imgui has the message, which can be before it's on screen. While the console is locked or a game is starting, the message waits.
- Three messages fit on screen, and the next ones follow when there's space. Once 16 are waiting or on screen, new ones are refused.
- If it fails, log the `Result`, because the user sees nothing then. That happens if `nx2-imgui.nso` isn't running or is older than 0.13.0, for example.
- Nobody can see which plugin a message is from, so make that clear in the text if it matters.
- Titles can have up to 63 bytes and texts 111. Longer ones are cut off.

The [notifications example](../examples/plugin/notifications/main.cpp) sends one of each type. [Apps](apps.md#notifications) and [game mods](game-mods.md#notifications) can use the same function.

## Limits

- `DisplaySize` is always 1280x720, and the overlay draws at 1920x1080.
- The game keeps running while the menu is open, but gets no input.
- Large areas that change in each frame are slow, because the CPU draws them.
- Draw callbacks are ignored. ImGui needs one to show an image with sharp pixels, so images are always smooth.
- The vertices, indices and new glyphs of a frame have to fit into 2 MB. New images don't count, because they are sent in pieces.
- `main` only has a stack of 8 KB. `Overlay_Run` gives your functions one with 64 KB, so do anything large in `OnStart`.
- The heap starts with 2 MB and grows up to 6 MB, and the draw data is in there too. For another maximum, define `__nx_heap_size` as a multiple of 2 MB.
- Text fields open a keyboard with ASCII characters and accented Latin letters. Hold a letter to see its accents. The keyboard also shows the field's label, even one that is hidden with `##`. It doesn't open for `InputTextMultiline`.
- Number fields open a number pad instead, and what you type replaces the old number.
- For hexadecimal numbers, set `ImGuiInputTextFlags_CharsHexadecimal`, so that the pad has A to F.
- `InputText` gets the pad with `CharsHexadecimal`, `CharsDecimal` or `CharsScientific`, and only replaces the old text with `AutoSelectAll`.
- Screenshots don't include the overlay.
